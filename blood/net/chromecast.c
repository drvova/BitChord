// The line to a Chromecast: one thread that keeps it, `bc_net_cast_run` in chromecast.blood, and TLS for it. Blood's own
// TLS speaks 1.3 only and wants a certificate that somebody vouches for. Many Chromecasts speak 1.2, and each made its
// certificate itself, so there is nothing to check it against. So here nobody's certificate is asked for, which is why
// this only ever calls addresses of a home network and only ever says what may be known there.
#if defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__) && !defined(__OBJC__)
// On iOS this is compiled with the host: see ios/net.m.
typedef int bc_net_cast_is_in_the_host;
#else
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../audio/sys.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

// 10/8, 100.64/10, 127/8, 169.254/16, 172.16/12 and 192.168/16
static bool cast_at_home(uint32_t ip) {
    return ip >> 24 == 10 || ip >> 22 == (100 << 2 | 1) || ip >> 24 == 127 || ip >> 16 == (169 << 8 | 254) || ip >> 20 == (172 << 4 | 1) || ip >> 16 == (192 << 8 | 168);
}

// ---- TLS, by whatever the system has. A line belongs to the thread that opened it.
#if defined(__ANDROID__)
// In android/chromecast.h, by way of Java.
extern bool bitchord_pipe_open(uint32_t ip, uint32_t port);
extern int64_t bitchord_pipe_read(uint8_t *out, size_t len, uint32_t ms);
extern bool bitchord_pipe_write(const uint8_t *data, size_t len);
extern void bitchord_pipe_close(void);
static bool tls_can(void) { return true; }
static bool tls_open(uint32_t ip, uint32_t port) { return bitchord_pipe_open(ip, port); }
static int64_t tls_read(uint8_t *out, size_t len, uint32_t ms) { return bitchord_pipe_read(out, len, ms); }
static bool tls_write(const uint8_t *data, size_t len) { return bitchord_pipe_write(data, len); }
static void tls_close(void) { bitchord_pipe_close(); }
#else
enum { DIAL_MS = 5000, SAY_MS = 5000 };
static int64_t cast_now(void) { return sys_now(); }
static bool cast_ready(int fd, bool out, int64_t until) {
    for (;;) {
        int64_t left = until - cast_now();
        int n = net_poll(fd, out, left > 0 ? (int)left : 0);
        if (n > 0) return true;
        if (n == 0 || !net_broken()) return false;
    }
}
static int cast_dial(uint32_t ip, uint32_t port) {
    int fd = net_socket(SOCK_STREAM);
    if (fd < 0) return -1;
    net_free_running(fd);
    net_prompt(fd);
    struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr.s_addr = htonl(ip)};
    if (connect(fd, (struct sockaddr *)&to, sizeof to) == 0 || (net_coming() && cast_ready(fd, true, cast_now() + DIAL_MS) && net_trouble(fd) == 0)) return fd;
    net_shut(fd);
    return -1;
}

#ifdef __APPLE__
// Out of favour since 13, and still there. What came after it only speaks through blocks and queues.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#include <CoreFoundation/CoreFoundation.h>
#include <Security/SecureTransport.h>
static _Thread_local struct { SSLContextRef ssl; int fd; } line;
static OSStatus wire_read(SSLConnectionRef c, void *data, size_t *len) {
    size_t did = 0;
    while (did < *len) {
        ssize_t n = recv((int)(intptr_t)c, (char *)data + did, *len - did, 0);
        if (n > 0) { did += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        OSStatus s = n == 0 ? errSSLClosedGraceful : errno == EAGAIN ? errSSLWouldBlock : errSSLClosedAbort;
        *len = did;
        return s;
    }
    return noErr;
}
static OSStatus wire_write(SSLConnectionRef c, const void *data, size_t *len) {
    size_t did = 0;
    while (did < *len) {
        ssize_t n = send((int)(intptr_t)c, (const char *)data + did, *len - did, 0);
        if (n > 0) { did += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        *len = did;
        return errno == EAGAIN ? errSSLWouldBlock : errSSLClosedAbort;
    }
    return noErr;
}
static bool tls_can(void) { return true; }
static void tls_close(void) {
    if (!line.ssl) return;
    SSLClose(line.ssl);
    CFRelease(line.ssl);
    line.ssl = NULL;
    net_shut(line.fd);
}
static bool tls_open(uint32_t ip, uint32_t port) {
    int fd = cast_dial(ip, port);
    if (fd < 0) return false;
    line.fd = fd;
    line.ssl = SSLCreateContext(NULL, kSSLClientSide, kSSLStreamType);
    if (!line.ssl) { net_shut(fd); return false; }
    int64_t until = cast_now() + DIAL_MS;
    // It stops where the certificate would be looked at, and is told to go on.
    if (SSLSetIOFuncs(line.ssl, wire_read, wire_write) == noErr && SSLSetConnection(line.ssl, (SSLConnectionRef)(intptr_t)fd) == noErr
        && SSLSetSessionOption(line.ssl, kSSLSessionOptionBreakOnServerAuth, true) == noErr) for (;;) {
        OSStatus s = SSLHandshake(line.ssl);
        if (s == noErr) return true;
        if (s == errSSLPeerAuthCompleted) continue;
        if (s != errSSLWouldBlock || !cast_ready(fd, false, until)) break;
    }
    tls_close();
    return false;
}
static int64_t tls_read(uint8_t *out, size_t len, uint32_t ms) {
    int64_t until = cast_now() + ms;
    for (;;) {
        size_t n = 0;
        OSStatus s = SSLRead(line.ssl, out, len, &n);
        if (n > 0) return (int64_t)n;
        if (s != errSSLWouldBlock) return -1;
        if (!cast_ready(line.fd, false, until)) return 0;
    }
}
static bool tls_write(const uint8_t *data, size_t len) {
    int64_t until = cast_now() + SAY_MS;
    size_t did = 0;
    OSStatus s = SSLWrite(line.ssl, data, len, &did);
    // It took all of that, but some is still on its way out: writing nothing moves it on.
    while (s == errSSLWouldBlock && cast_ready(line.fd, true, until)) s = SSLWrite(line.ssl, NULL, 0, &did);
    return s == noErr;
}
#pragma clang diagnostic pop
#elif defined(_WIN32)
// Schannel: what goes over the wire is asked of it, and sent and fetched here.
#define SECURITY_WIN32
#include <security.h>
#include <schannel.h>
#ifndef SP_PROT_TLS1_2_CLIENT
#define SP_PROT_TLS1_2_CLIENT 0x800
#endif
enum { WIRE_ROOM = 65536, WIRE_ASKS = ISC_REQ_STREAM | ISC_REQ_CONFIDENTIALITY | ISC_REQ_REPLAY_DETECT | ISC_REQ_SEQUENCE_DETECT | ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_MANUAL_CRED_VALIDATION | ISC_REQ_USE_SUPPLIED_CREDS };
// `in` has what came and isn't read yet, and after `WIRE_ROOM` there is `plain`, what was in the last of it.
static _Thread_local struct { CredHandle who; CtxtHandle talk; SecPkgContext_StreamSizes sizes; uint8_t *in; size_t have, plain, plain_at; int fd; bool open, agreed; } line;

static bool wire_send(const uint8_t *b, size_t n) {
    int64_t until = cast_now() + SAY_MS;
    while (n) {
        int64_t some = net_send(line.fd, b, n);
        if (some > 0) { b += some; n -= (size_t)some; continue; }
        if (some == 0 || !net_again() || !cast_ready(line.fd, true, until)) return false;
    }
    return true;
}
// More of what comes: 1, 0 when it is late, and -1 when it is over.
static int wire_more(int64_t until) {
    for (;;) {
        if (line.have >= WIRE_ROOM) return -1;
        int64_t some = net_recv(line.fd, line.in + line.have, WIRE_ROOM - line.have);
        if (some > 0) { line.have += (size_t)some; return 1; }
        if (some == 0 || !net_again()) return -1;
        if (!cast_ready(line.fd, false, until)) return 0;
    }
}
// Leaves the last `n` of what came.
static void wire_keep(size_t n) {
    if (n > line.have) n = 0;
    memmove(line.in, line.in + line.have - n, n);
    line.have = n;
}
static bool tls_can(void) { return true; }
static void tls_close(void) {
    if (!line.open) return;
    if (line.agreed) {
        DWORD bye = SCHANNEL_SHUTDOWN, got = 0;
        SecBuffer b = {sizeof bye, SECBUFFER_TOKEN, &bye}, o = {0, SECBUFFER_TOKEN, NULL};
        SecBufferDesc all = {SECBUFFER_VERSION, 1, &b}, out = {SECBUFFER_VERSION, 1, &o};
        if (ApplyControlToken(&line.talk, &all) == SEC_E_OK) InitializeSecurityContextW(&line.who, &line.talk, NULL, WIRE_ASKS, 0, 0, NULL, 0, &line.talk, &out, &got, NULL);
        if (o.pvBuffer) { net_send(line.fd, o.pvBuffer, o.cbBuffer); FreeContextBuffer(o.pvBuffer); }
    }
    if (line.talk.dwLower || line.talk.dwUpper) DeleteSecurityContext(&line.talk);
    if (line.who.dwLower || line.who.dwUpper) FreeCredentialsHandle(&line.who);
    net_shut(line.fd);
    free(line.in);
    memset(&line, 0, sizeof line);
}
static bool tls_open(uint32_t ip, uint32_t port) {
    int fd = cast_dial(ip, port);
    if (fd < 0) return false;
    memset(&line, 0, sizeof line);
    line.fd = fd;
    line.open = true;
    line.in = malloc(WIRE_ROOM * 2);
    // Which leaves the certificate to whoever asks, who doesn't look.
    SCHANNEL_CRED want = {.dwVersion = SCHANNEL_CRED_VERSION, .grbitEnabledProtocols = SP_PROT_TLS1_2_CLIENT, .dwFlags = SCH_CRED_MANUAL_CRED_VALIDATION | SCH_CRED_NO_DEFAULT_CREDS};
    if (!line.in || AcquireCredentialsHandleW(NULL, (wchar_t *)UNISP_NAME_W, SECPKG_CRED_OUTBOUND, NULL, &want, NULL, NULL, &line.who, NULL) != SEC_E_OK) { tls_close(); return false; }
    int64_t until = cast_now() + DIAL_MS;
    bool first = true;
    for (;;) {
        SecBuffer in[2] = {{(ULONG)line.have, SECBUFFER_TOKEN, line.in}, {0, SECBUFFER_EMPTY, NULL}}, o = {0, SECBUFFER_TOKEN, NULL};
        SecBufferDesc came = {SECBUFFER_VERSION, 2, in}, out = {SECBUFFER_VERSION, 1, &o};
        DWORD got = 0;
        SECURITY_STATUS s = InitializeSecurityContextW(&line.who, first ? NULL : &line.talk, NULL, WIRE_ASKS, 0, 0, first ? NULL : &came, 0, &line.talk, &out, &got, NULL);
        bool sent = true;
        if (o.pvBuffer) { sent = !o.cbBuffer || wire_send(o.pvBuffer, o.cbBuffer); FreeContextBuffer(o.pvBuffer); }
        if (!sent) break;
        if (s == SEC_E_INCOMPLETE_MESSAGE) { if (wire_more(until) <= 0) break; continue; }
        if (s != SEC_E_OK && s != SEC_I_CONTINUE_NEEDED) break;
        wire_keep(!first && in[1].BufferType == SECBUFFER_EXTRA ? in[1].cbBuffer : 0);
        first = false;
        if (s == SEC_E_OK) {
            line.agreed = true;
            if (QueryContextAttributesW(&line.talk, SECPKG_ATTR_STREAM_SIZES, &line.sizes) == SEC_E_OK) return true;
            break;
        }
        if (line.have == 0 && wire_more(until) <= 0) break;
    }
    tls_close();
    return false;
}
static int64_t tls_read(uint8_t *out, size_t len, uint32_t ms) {
    int64_t until = cast_now() + ms;
    for (;;) {
        if (line.plain) {
            size_t n = line.plain < len ? line.plain : len;
            memcpy(out, line.in + WIRE_ROOM + line.plain_at, n);
            line.plain -= n;
            line.plain_at += n;
            return (int64_t)n;
        }
        SECURITY_STATUS s = SEC_E_INCOMPLETE_MESSAGE;
        if (line.have) {
            SecBuffer b[4] = {{(ULONG)line.have, SECBUFFER_DATA, line.in}, {0, SECBUFFER_EMPTY, NULL}, {0, SECBUFFER_EMPTY, NULL}, {0, SECBUFFER_EMPTY, NULL}};
            SecBufferDesc all = {SECBUFFER_VERSION, 4, b};
            s = DecryptMessage(&line.talk, &all, 0, NULL);
            if (s == SEC_E_OK) {
                size_t left = 0;
                for (int i = 1; i < 4; i++) {
                    if (b[i].BufferType == SECBUFFER_DATA && b[i].cbBuffer <= WIRE_ROOM) { memcpy(line.in + WIRE_ROOM, b[i].pvBuffer, b[i].cbBuffer); line.plain = b[i].cbBuffer; line.plain_at = 0; }
                    if (b[i].BufferType == SECBUFFER_EXTRA) left = b[i].cbBuffer;
                }
                wire_keep(left);
                continue;
            }
        }
        // It said goodbye, or wants to agree anew, which no Chromecast does.
        if (s != SEC_E_INCOMPLETE_MESSAGE) return -1;
        int n = wire_more(until);
        if (n <= 0) return n;
    }
}
static bool tls_write(const uint8_t *data, size_t len) {
    while (len) {
        size_t n = len < line.sizes.cbMaximumMessage ? len : line.sizes.cbMaximumMessage, most = line.sizes.cbHeader + n + line.sizes.cbTrailer;
        uint8_t *m = malloc(most);
        if (!m) return false;
        memcpy(m + line.sizes.cbHeader, data, n);
        SecBuffer b[4] = {{line.sizes.cbHeader, SECBUFFER_STREAM_HEADER, m}, {(ULONG)n, SECBUFFER_DATA, m + line.sizes.cbHeader}, {line.sizes.cbTrailer, SECBUFFER_STREAM_TRAILER, m + line.sizes.cbHeader + n}, {0, SECBUFFER_EMPTY, NULL}};
        SecBufferDesc all = {SECBUFFER_VERSION, 4, b};
        bool ok = EncryptMessage(&line.talk, 0, &all, 0) == SEC_E_OK && wire_send(m, (size_t)b[0].cbBuffer + b[1].cbBuffer + b[2].cbBuffer);
        free(m);
        if (!ok) return false;
        data += n;
        len -= n;
    }
    return true;
}
#else
// OpenSSL, which nearly every Linux has. Where there is none, there are no Chromecasts.
#include <dlfcn.h>
static struct {
    void *(*method)(void), *(*context)(const void *), *(*make)(void *);
    void (*context_free)(void *), (*verify)(void *, int, void *), (*drop)(void *), (*forget)(void);
    int (*wire)(void *, int), (*shake)(void *), (*read)(void *, void *, int), (*write)(void *, const void *, int), (*trouble)(const void *, int), (*shut)(void *);
    void *shared;
} tls;
static _Thread_local struct { void *ssl; int fd; } line;
static void tls_find(void) {
    void *lib = dlopen("libssl.so.3", RTLD_NOW | RTLD_LOCAL);
    if (!lib) lib = dlopen("libssl.so.1.1", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return;
    const struct { void **to; const char *name; } all[] = {
        {(void **)&tls.method, "TLS_client_method"}, {(void **)&tls.context, "SSL_CTX_new"}, {(void **)&tls.make, "SSL_new"},
        {(void **)&tls.context_free, "SSL_CTX_free"}, {(void **)&tls.verify, "SSL_CTX_set_verify"}, {(void **)&tls.drop, "SSL_free"}, {(void **)&tls.forget, "ERR_clear_error"},
        {(void **)&tls.wire, "SSL_set_fd"}, {(void **)&tls.shake, "SSL_connect"}, {(void **)&tls.read, "SSL_read"}, {(void **)&tls.write, "SSL_write"},
        {(void **)&tls.trouble, "SSL_get_error"}, {(void **)&tls.shut, "SSL_shutdown"},
    };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) if (!(*all[i].to = dlsym(lib, all[i].name))) return;
    void *c = tls.context(tls.method());
    if (c) tls.verify(c, 0 /* SSL_VERIFY_NONE */, NULL);
    tls.shared = c;
}
static bool tls_can(void) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, tls_find);
    return tls.shared != NULL;
}
// Whether to try again after `n`, once the wire is ready for what it wants.
static bool tls_go_on(int n, int64_t until, bool *late) {
    int why = tls.trouble(line.ssl, n);
    if (why != 2 && why != 3) return false;  // SSL_ERROR_WANT_READ and _WRITE
    if (cast_ready(line.fd, why != 2, until)) return true;
    *late = true;
    return false;
}
static void tls_close(void) {
    if (!line.ssl) return;
    tls.forget();
    tls.shut(line.ssl);
    tls.drop(line.ssl);
    line.ssl = NULL;
    net_shut(line.fd);
}
static bool tls_open(uint32_t ip, uint32_t port) {
    if (!tls_can()) return false;
    // It writes to the socket in its own way, and one that is closed would end the app. This is the line's own thread.
    sigset_t pipe;
    sigemptyset(&pipe);
    sigaddset(&pipe, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipe, NULL);
    int fd = cast_dial(ip, port);
    if (fd < 0) return false;
    line.fd = fd;
    line.ssl = tls.make(tls.shared);
    if (!line.ssl) { net_shut(fd); return false; }
    int64_t until = cast_now() + DIAL_MS;
    bool late = false;
    if (tls.wire(line.ssl, fd) == 1) for (;;) {
        tls.forget();
        int n = tls.shake(line.ssl);
        if (n == 1) return true;
        if (!tls_go_on(n, until, &late)) break;
    }
    tls_close();
    return false;
}
static int64_t tls_read(uint8_t *out, size_t len, uint32_t ms) {
    int64_t until = cast_now() + ms;
    for (bool late = false;;) {
        tls.forget();
        int n = tls.read(line.ssl, out, len > 65536 ? 65536 : (int)len);
        if (n > 0) return n;
        if (!tls_go_on(n, until, &late)) return late ? 0 : -1;
    }
}
static bool tls_write(const uint8_t *data, size_t len) {
    int64_t until = cast_now() + SAY_MS;
    if (len == 0 || len > 1 << 20) return len == 0;
    for (bool late = false;;) {
        tls.forget();
        int n = tls.write(line.ssl, data, (int)len);
        if (n > 0) return true;  // all of it, or it isn't done
        if (!tls_go_on(n, until, &late)) return false;
    }
}
#endif
#endif

bool bc_net_cast_can(void) { return tls_can(); }
bool bc_net_cast_open(uint32_t ip, uint32_t port) { return cast_at_home(ip) && port > 0 && port < 65536 && tls_open(ip, port); }
// How much came, 0 when nothing did in `ms`, -1 when it is over.
int64_t bc_net_cast_read(uint8_t *out, size_t len, uint32_t ms) { return tls_read(out, len, ms); }
bool bc_net_cast_write(const uint8_t *data, size_t len) { return tls_write(data, len); }

// ---- between the thread and the app: a new call ends the one before.
enum { OVER = -2, NOTHING = -1, ANEW = 101, COMING = 1 << 8 | 255, REFUSED = 4, GONE = 5 };
static struct { sys_lock lock; uint32_t call, sum; int32_t loud; bool anew; } cast_box = {.lock = SYS_LOCK_NEW, .loud = NOTHING};
typedef struct { uint32_t ip, port, call; size_t len; uint8_t url[]; } CastCall;
extern void bc_net_cast_run(uint32_t ip, uint32_t port, const uint8_t *url, size_t len, uint32_t call);

void bc_net_cast_note(uint32_t call, uint32_t sum) {
    sys_lock_take(&cast_box.lock);
    // A request that hasn't been picked up yet is newer than this.
    if (call == cast_box.call && !cast_box.anew) cast_box.sum = sum;
    sys_lock_drop(&cast_box.lock);
}
// What the thread is to do: OVER, NOTHING, ANEW, or a volume of a hundred.
int32_t bc_net_cast_due(uint32_t call) {
    sys_lock_take(&cast_box.lock);
    int32_t n = NOTHING;
    if (call != cast_box.call) n = OVER;
    else if (cast_box.anew) { n = ANEW; cast_box.anew = false; }
    else if (cast_box.loud >= 0) { n = cast_box.loud; cast_box.loud = NOTHING; }
    sys_lock_drop(&cast_box.lock);
    return n;
}
static void *cast_talk(void *arg) {
    CastCall *c = arg;
    bc_net_cast_run(c->ip, c->port, c->url, c->len, c->call);
    tls_close();
    sys_lock_take(&cast_box.lock);
    if (c->call == cast_box.call && cast_box.sum >> 8 != REFUSED) cast_box.sum = GONE << 8 | 255;
    sys_lock_drop(&cast_box.lock);
    free(c);
    return NULL;
}
void bc_net_cast_hang_up(void) {
    sys_lock_take(&cast_box.lock);
    cast_box.call++;
    cast_box.sum = GONE << 8 | 255;
    cast_box.loud = NOTHING;
    cast_box.anew = false;
    sys_lock_drop(&cast_box.lock);
}
// The number of the call, or 0.
uint32_t bc_net_cast_dial(uint32_t ip, uint32_t port, const uint8_t *url, size_t len) {
    CastCall *c = malloc(sizeof *c + len);
    if (!c) return 0;
    *c = (CastCall){ip, port, 0, len};
    if (len) memcpy(c->url, url, len);
    sys_lock_take(&cast_box.lock);
    if (++cast_box.call == 0) cast_box.call = 1;
    uint32_t call = c->call = cast_box.call;
    cast_box.sum = COMING;
    cast_box.loud = NOTHING;
    cast_box.anew = false;
    sys_lock_drop(&cast_box.lock);
    if (sys_thread(cast_talk, c, 8 << 20)) return call;
    free(c);
    bc_net_cast_hang_up();
    return 0;
}
// A volume of a hundred, or ANEW.
void bc_net_cast_say(int32_t what) {
    sys_lock_take(&cast_box.lock);
    if (what == ANEW) { cast_box.anew = true; cast_box.sum = 1 << 8 | (cast_box.sum & 255); } else if (what >= 0 && what <= 100) cast_box.loud = what;
    sys_lock_drop(&cast_box.lock);
}
// How the call is once it isn't `known` any more, or after `ms`. One that isn't the current one is gone; 0 is whichever is.
uint32_t bc_net_cast_wait(uint32_t call, uint32_t known, uint32_t ms) {
    for (uint32_t past = 0;; past += 20) {
        sys_lock_take(&cast_box.lock);
        uint32_t sum = !call || call == cast_box.call ? cast_box.sum : GONE << 8 | 255;
        sys_lock_drop(&cast_box.lock);
        if (sum != known || past >= ms) return sum;
        sys_sleep(20);
    }
}

// ---- finding them where the app may not send to everybody at once: on iOS, which has a service for it.
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
#include <dns_sd.h>
typedef struct { char name[256], place[256]; uint32_t on; } Found;
typedef struct { Found all[16]; size_t n; char host[1024], called[256]; uint32_t ip, port; bool done; } Looking;
static void DNSSD_API look_found(DNSServiceRef r, DNSServiceFlags f, uint32_t on, DNSServiceErrorType bad, const char *name, const char *kind, const char *place, void *to) {
    (void)r; (void)kind;
    Looking *l = to;
    if (bad || !(f & kDNSServiceFlagsAdd) || l->n >= 16) return;
    for (size_t i = 0; i < l->n; i++) if (!strcmp(l->all[i].name, name)) return;
    Found *x = &l->all[l->n++];
    snprintf(x->name, sizeof x->name, "%s", name);
    snprintf(x->place, sizeof x->place, "%s", place);
    x->on = on;
}
static void DNSSD_API look_resolved(DNSServiceRef r, DNSServiceFlags f, uint32_t on, DNSServiceErrorType bad, const char *full, const char *host, uint16_t port, uint16_t len, const unsigned char *text, void *to) {
    (void)r; (void)f; (void)on; (void)full;
    Looking *l = to;
    l->done = true;
    if (bad) return;
    snprintf(l->host, sizeof l->host, "%s", host);
    l->port = ntohs(port);
    uint8_t n = 0;
    const void *fn = TXTRecordGetValuePtr(len, text, "fn", &n);
    if (fn) { memcpy(l->called, fn, n); l->called[n] = 0; }
}
static void DNSSD_API look_address(DNSServiceRef r, DNSServiceFlags f, uint32_t on, DNSServiceErrorType bad, const char *host, const struct sockaddr *at, uint32_t ttl, void *to) {
    (void)r; (void)f; (void)on; (void)host; (void)ttl;
    Looking *l = to;
    if (bad || !at || at->sa_family != AF_INET) return;
    l->ip = ntohl(((const struct sockaddr_in *)at)->sin_addr.s_addr);
    l->done = true;
}
static void look(DNSServiceRef r, Looking *l, uint32_t ms) {
    for (int64_t until = cast_now() + ms; !l->done && cast_ready(DNSServiceRefSockFD(r), false, until);) if (DNSServiceProcessResult(r)) break;
    DNSServiceRefDeallocate(r);
}
// Lines of a name, a tab, "address:port". The length of it.
uint64_t bc_net_cast_find(uint8_t *out, size_t cap) {
    Looking *l = calloc(1, sizeof *l);
    DNSServiceRef r;
    size_t n = 0;
    if (l && !DNSServiceBrowse(&r, 0, 0, "_googlecast._tcp", "local.", look_found, l)) look(r, l, 2000);
    for (size_t i = 0; l && i < l->n; i++) {
        Found *x = &l->all[i];
        l->done = false; l->port = 0; l->ip = 0; l->called[0] = 0;
        if (DNSServiceResolve(&r, 0, x->on, x->name, "_googlecast._tcp", x->place, look_resolved, l)) continue;
        look(r, l, 1000);
        l->done = false;
        if (!l->port || DNSServiceGetAddrInfo(&r, 0, x->on, kDNSServiceProtocol_IPv4, l->host, look_address, l)) continue;
        look(r, l, 1000);
        if (!l->ip) continue;
        for (char *c = l->called; *c; c++) if (*c == '\n' || *c == '\t') *c = ' ';
        char row[400];
        int len = snprintf(row, sizeof row, "%s\t%u.%u.%u.%u:%u\n", l->called[0] ? l->called : "Chromecast", l->ip >> 24, l->ip >> 16 & 255, l->ip >> 8 & 255, l->ip & 255, l->port);
        if (len > 0 && (size_t)len < sizeof row && n + (size_t)len <= cap) { memcpy(out + n, row, (size_t)len); n += (size_t)len; }
    }
    free(l);
    return n;
}
#else
uint64_t bc_net_cast_find(uint8_t *out, size_t cap) { (void)out; (void)cap; return 0; }
#endif
#endif
