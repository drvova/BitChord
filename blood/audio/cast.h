// What is heard, for a speaker on the network: an endless WAV that it fetches from here. The output goes on, silent,
// because it keeps the time. The speaker asks with a key in the address that nobody else at home knows.
#if !defined(_WIN32)
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

// A speaker that connects gets the last two seconds at once, and has those in hand from then on. A Chromecast doesn't begin
// with so little, or stops again to get more: it gets eight.
enum { CAST_RING = RATE * 12, CAST_AHEAD = RATE * 2, CAST_FAR = RATE * 8, CAST_MOST = 4 };
static struct {
    _Atomic bool on;
    _Atomic uint64_t wrote;     // frames since it began
    _Atomic uint32_t turn;      // one for each time it was turned on: a thread of an earlier one ends
    _Atomic int listeners;
    char key[33];
    int16_t ring[CAST_RING * 2];
} cast;

// On the audio thread: takes what would be heard, and leaves silence.
static void cast_take(float *out, uint32_t n) {
    if (!atomic_load_explicit(&cast.on, memory_order_acquire)) return;
    uint64_t at = atomic_load_explicit(&cast.wrote, memory_order_relaxed);
    for (uint32_t i = 0; i < n; i++, at++) for (int s = 0; s < 2; s++) {
        float v = out[i * 2 + s] * 32767.0f;
        cast.ring[at % CAST_RING * 2 + s] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : lrintf(v));
    }
    atomic_store_explicit(&cast.wrote, at, memory_order_release);
    memset(out, 0, n * 2 * sizeof(float));
}

static bool cast_send(int to, const void *b, size_t n) {
    for (const char *p = b; n;) {
        ssize_t some = send(to, p, n, MSG_NOSIGNAL);
        if (some < 0 && errno == EINTR) continue;
        if (some <= 0) return false;
        p += some;
        n -= (size_t)some;
    }
    return true;
}

typedef struct { int fd; uint32_t turn; } CastGuest;

static void *cast_serve(void *arg) {
    CastGuest me = *(CastGuest *)arg;
    free(arg);
    char ask[2049], line[64];
    size_t n = 0;
    ask[0] = 0;
    while (n < sizeof ask - 1 && !strstr(ask, "\r\n\r\n")) {
        ssize_t some = recv(me.fd, ask + n, sizeof ask - 1 - n, 0);
        if (some <= 0) break;
        n += (size_t)some;
        ask[n] = 0;
    }
    bool head = !strncmp(ask, "HEAD ", 5);
    snprintf(line, sizeof line, " /%s/bitchord.wav", cast.key);
    const char *no = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    const char *yes = "HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\nConnection: close\r\nCache-Control: no-cache\r\nAccept-Ranges: none\r\n"
        "transferMode.dlna.org: Streaming\r\ncontentFeatures.dlna.org: DLNA.ORG_OP=00;DLNA.ORG_CI=1;DLNA.ORG_FLAGS=01700000000000000000000000000000\r\n\r\n";
    bool good = (head || !strncmp(ask, "GET ", 4)) && !strncmp(ask + (head ? 4 : 3), line, strlen(line));
    // The app asks for more with "?8".
    const char *rest = good ? ask + (head ? 4 : 3) + strlen(line) : "";
    const uint64_t ahead = !strncmp(rest, "?8 ", 3) ? CAST_FAR : CAST_AHEAD;
    good = ahead == CAST_FAR || *rest == ' ';
    if (!good || head) { cast_send(me.fd, good ? yes : no, strlen(good ? yes : no)); goto end; }
    // As long as a WAV can say, which players take for no end.
    static const uint8_t wav[44] = { 'R','I','F','F',255,255,255,255,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,2,0,
        RATE & 255, RATE >> 8 & 255, RATE >> 16, 0, (RATE * 4) & 255, (RATE * 4) >> 8 & 255, (RATE * 4) >> 16, 0, 4,0,16,0,'d','a','t','a',255,255,255,255 };
    if (!cast_send(me.fd, yes, strlen(yes)) || !cast_send(me.fd, wav, sizeof wav)) goto end;
    atomic_fetch_add(&cast.listeners, 1);
    uint64_t at = atomic_load(&cast.wrote);
    // It begins with the silence that there is too little of, and always has as much in hand.
    static const int16_t none[4096 * 2];
    for (uint64_t lack = at < ahead ? ahead - at : 0; lack;) {
        uint64_t some = lack < 4096 ? lack : 4096;
        if (!cast_send(me.fd, none, (size_t)some * 4)) goto done;
        lack -= some;
    }
    at = at > ahead ? at - ahead : 0;
    while (atomic_load(&cast.on) && atomic_load(&cast.turn) == me.turn) {
        uint64_t to = atomic_load_explicit(&cast.wrote, memory_order_acquire);
        // Too slow: what it missed is written over soon.
        if (to - at > CAST_RING - RATE / 2) at = to - ahead;
        if (at == to) { ma_sleep(10); continue; }
        uint64_t some = to - at < 4096 ? to - at : 4096, left = CAST_RING - at % CAST_RING;
        if (some > left) some = left;
        if (!cast_send(me.fd, cast.ring + at % CAST_RING * 2, (size_t)some * 4)) break;
        at += some;
    }
done:
    atomic_fetch_sub(&cast.listeners, 1);
end:
    close(me.fd);
    return NULL;
}

static void *cast_wait(void *arg) {
    CastGuest me = *(CastGuest *)arg;
    free(arg);
    int all = 0;
    while (atomic_load(&cast.on) && atomic_load(&cast.turn) == me.turn) {
        struct pollfd p = { me.fd, POLLIN, 0 };
        if (poll(&p, 1, 200) <= 0) continue;
        int fd = accept(me.fd, NULL, NULL);
        if (fd < 0) continue;
        struct timeval wait = { 10, 0 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait);
#ifdef SO_NOSIGPIPE
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &(int){ 1 }, sizeof(int));
#endif
        CastGuest *guest = malloc(sizeof *guest);
        pthread_t t;
        // A speaker may look a few times before it plays; one that never stops asking gets nothing.
        if (guest && atomic_load(&cast.listeners) < CAST_MOST && ++all < 1000) {
            *guest = (CastGuest){ fd, me.turn };
            if (!pthread_create(&t, NULL, cast_serve, guest)) { pthread_detach(t); continue; }
        }
        free(guest);
        close(fd);
    }
    close(me.fd);
    return NULL;
}

void bc_audio_cast_stop(void) {
    atomic_store(&cast.on, false);
    atomic_fetch_add(&cast.turn, 1);
}

// Starts to serve it for the speaker at `ip`, four bytes in a number. The address it should fetch, and its length; 0 when that can't be.
uint32_t bc_audio_cast_start(uint32_t ip, uint8_t *out, size_t cap) {
    bc_audio_cast_stop();
    // Which of this device's addresses the speaker sees: a socket to it knows, and sends nothing.
    struct sockaddr_in there = { .sin_family = AF_INET, .sin_port = htons(9), .sin_addr.s_addr = htonl(ip) }, here = { 0 };
    socklen_t len = sizeof here;
    int probe = socket(AF_INET, SOCK_DGRAM, 0);
    if (probe < 0) return 0;
    bool known = !connect(probe, (struct sockaddr *)&there, sizeof there) && !getsockname(probe, (struct sockaddr *)&here, &len);
    close(probe);
    uint8_t random[16];
    FILE *f = known ? fopen("/dev/urandom", "rb") : NULL;
    known = f && fread(random, 1, sizeof random, f) == sizeof random;
    if (f) fclose(f);
    int door = known ? socket(AF_INET, SOCK_STREAM, 0) : -1;
    if (door < 0) return 0;
    here.sin_port = 0;
    len = sizeof here;
    CastGuest *me = malloc(sizeof *me);
    pthread_t t;
    if (!me || bind(door, (struct sockaddr *)&here, sizeof here) || listen(door, 4) || getsockname(door, (struct sockaddr *)&here, &len)) { free(me); close(door); return 0; }
    for (int i = 0; i < 16; i++) snprintf(cast.key + i * 2, 3, "%02x", random[i]);
    char name[INET_ADDRSTRLEN], url[128];
    inet_ntop(AF_INET, &here.sin_addr, name, sizeof name);
    int n = snprintf(url, sizeof url, "http://%s:%d/%s/bitchord.wav", name, ntohs(here.sin_port), cast.key);
    if (n <= 0 || (size_t)n > cap) { free(me); close(door); return 0; }
    memset(cast.ring, 0, sizeof cast.ring);
    // Two seconds of nothing to begin with.
    atomic_store(&cast.wrote, CAST_AHEAD);
    *me = (CastGuest){ door, atomic_load(&cast.turn) };
    atomic_store_explicit(&cast.on, true, memory_order_release);
    if (pthread_create(&t, NULL, cast_wait, me)) { bc_audio_cast_stop(); free(me); close(door); return 0; }
    pthread_detach(t);
    memcpy(out, url, (size_t)n);
    return (uint32_t)n;
}

// How many are listening.
uint32_t bc_audio_cast_listeners(void) { return (uint32_t)atomic_load(&cast.listeners); }
#else
// It never is, and `exact.h` asks.
static struct { _Atomic bool on; } cast;
static void cast_take(float *out, uint32_t n) { (void)out; (void)n; }
void bc_audio_cast_stop(void) {}
uint32_t bc_audio_cast_start(uint32_t ip, uint8_t *out, size_t cap) { (void)ip; (void)out; (void)cap; return 0; }
uint32_t bc_audio_cast_listeners(void) { return 0; }
#endif
