// One thread for each request. Blood's HTTP client waits for the answer, so it must not run on the
// thread that draws; `bc_net_run`, in net.blood, is that client, and this is what calls it.
#if defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__) && !defined(__OBJC__)
// On iOS this is compiled with the host: see ios/net.m.
typedef int bc_net_is_in_the_host;
#else
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <pthread.h>
#include <spawn.h>
#include <sys/wait.h>
#endif
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

enum { SLOTS = 8, MAX_REPLY = 8 << 20 };
enum { FREE, BUSY, DONE };

typedef struct {
    atomic_int state;
    char *url, *body, *who;
    size_t url_len, body_len, who_len;
    uint8_t *reply;
    int64_t reply_len;  // -1 when the request failed
} Slot;
static Slot slots[SLOTS];

extern int64_t bc_net_run(const uint8_t *url, size_t url_len, const uint8_t *body, size_t body_len, const uint8_t *who, size_t who_len, uint8_t *out, size_t out_len);

static void let_go(Slot *s) {
    free(s->url);
    free(s->body);
    free(s->who);
}

static void work(Slot *s) {
    uint8_t *out = malloc(MAX_REPLY);
    int64_t n = out ? bc_net_run((const uint8_t *)s->url, s->url_len, (const uint8_t *)s->body, s->body_len, (const uint8_t *)s->who, s->who_len, out, MAX_REPLY) : 0;
    // 0 is also what a trap in there comes back as.
    s->reply_len = n > 0 && n <= MAX_REPLY ? n : -1;
    uint8_t *fit = n > 0 ? realloc(out, (size_t)n) : NULL;
    if (n <= 0) free(out);
    s->reply = n > 0 ? (fit ? fit : out) : NULL;
    let_go(s);
    atomic_store(&s->state, DONE);
}
#ifdef _WIN32
static DWORD WINAPI enter(void *s) { work(s); return 0; }
static bool begin(Slot *s) {
    HANDLE t = CreateThread(NULL, 8 << 20, enter, s, 0, NULL);
    if (t) CloseHandle(t);
    return t != NULL;
}
#else
static void *enter(void *s) { work(s); return NULL; }
static bool begin(Slot *s) {
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&a, 8 << 20);
    bool ok = pthread_create(&t, &a, enter, s) == 0;
    pthread_attr_destroy(&a);
    return ok;
}
#endif

static char *copy(const uint8_t *p, size_t n) {
    char *c = malloc(n + 1);
    if (!c) return NULL;
    if (n) memcpy(c, p, n);
    c[n] = 0;
    return c;
}

// Asks for `url`, posting `body` unless it is empty, as `who`, which may be empty. The request's number, or 0 when all are in use.
uint32_t bc_net_start(const uint8_t *url, size_t url_len, const uint8_t *body, size_t body_len, const uint8_t *who, size_t who_len) {
    for (int i = 0; i < SLOTS; i++) {
        Slot *s = &slots[i];
        int want = FREE;
        if (!atomic_compare_exchange_strong(&s->state, &want, BUSY)) continue;
        s->url = copy(url, url_len);
        s->body = copy(body, body_len);
        s->who = copy(who, who_len);
        s->url_len = url_len;
        s->body_len = body_len;
        s->who_len = who_len;
        s->reply = NULL;
        if (s->url && s->body && s->who && begin(s)) return (uint32_t)i + 1;
        let_go(s);
        atomic_store(&s->state, FREE);
        return 0;
    }
    return 0;
}

// -2 while waiting, -1 when it failed, and otherwise the length of the reply.
int64_t bc_net_size(uint32_t id) {
    if (id < 1 || id > SLOTS || atomic_load(&slots[id - 1].state) != DONE) return -2;
    return slots[id - 1].reply_len;
}

// Copies the reply out and gives the number back.
void bc_net_take(uint32_t id, uint8_t *out, size_t len) {
    if (id < 1 || id > SLOTS) return;
    Slot *s = &slots[id - 1];
    if (atomic_load(&s->state) != DONE) return;
    if (s->reply && s->reply_len >= 0 && len >= (size_t)s->reply_len) memcpy(out, s->reply, (size_t)s->reply_len);
    free(s->reply);
    s->reply = NULL;
    atomic_store(&s->state, FREE);
}

// The line to a party's server: one thread that keeps a WebSocket, `bc_net_line_run` in line.blood, and
// two lists between it and the app. A new call, or none, ends the one before.
typedef struct Said {
    struct Said *next;
    uint64_t at;
    size_t len;
    uint8_t text[];
} Said;
typedef struct { Said *first, **last; size_t count; } Pile;
enum { DOWN, DIALING, UP, MAX_SAID = 512 };
static Pile spoken = {NULL, &spoken.first, 0}, heard = {NULL, &heard.first, 0};
static atomic_flag line_lock = ATOMIC_FLAG_INIT;
static uint32_t line_call;  // the call that counts; the rest are under `line_lock` too
static int line_state;

extern void bc_net_line_run(const uint8_t *url, size_t url_len, const uint8_t *token, size_t token_len, uint32_t call);

// Held for a few instructions at a time.
static void lock_line(void) { while (atomic_flag_test_and_set_explicit(&line_lock, memory_order_acquire)) {} }
static void unlock_line(void) { atomic_flag_clear_explicit(&line_lock, memory_order_release); }
static void push(Pile *p, Said *s) { *p->last = s; p->last = &s->next; p->count++; }
static Said *pop(Pile *p) {
    Said *s = p->first;
    if (!s) return NULL;
    p->first = s->next;
    if (!p->first) p->last = &p->first;
    p->count--;
    return s;
}
static void clear(Pile *p) { for (Said *s; (s = pop(p));) free(s); }
static Said *said(const uint8_t *text, size_t len, uint64_t at) {
    Said *s = malloc(sizeof *s + len);
    if (!s) return NULL;
    s->next = NULL;
    s->at = at;
    s->len = len;
    if (len) memcpy(s->text, text, len);
    return s;
}

typedef struct { char *url, *token; size_t url_len, token_len; uint32_t call; } Call;
static void end_call(Call *c) { free(c->url); free(c->token); free(c); }
static void talk(Call *c) {
    bc_net_line_run((const uint8_t *)c->url, c->url_len, (const uint8_t *)c->token, c->token_len, c->call);
    lock_line();
    if (line_call == c->call) line_state = DOWN;
    unlock_line();
    end_call(c);
}
#ifdef _WIN32
static DWORD WINAPI enter_talk(void *c) { talk(c); return 0; }
static bool begin_talk(Call *c) {
    HANDLE t = CreateThread(NULL, 8 << 20, enter_talk, c, 0, NULL);
    if (t) CloseHandle(t);
    return t != NULL;
}
#else
static void *enter_talk(void *c) { talk(c); return NULL; }
static bool begin_talk(Call *c) {
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&a, 8 << 20);
    bool ok = pthread_create(&t, &a, enter_talk, c) == 0;
    pthread_attr_destroy(&a);
    return ok;
}
#endif

void bc_net_line_hang_up(void) {
    lock_line();
    line_call++;
    line_state = DOWN;
    clear(&spoken);
    clear(&heard);
    unlock_line();
}
bool bc_net_line_dial(const uint8_t *url, size_t url_len, const uint8_t *token, size_t token_len) {
    bc_net_line_hang_up();
    Call *c = calloc(1, sizeof *c);
    if (!c) return false;
    *c = (Call){copy(url, url_len), copy(token, token_len), url_len, token_len, 0};
    if (!c->url || !c->token) { end_call(c); return false; }
    lock_line();
    c->call = line_call;
    line_state = DIALING;
    unlock_line();
    if (begin_talk(c)) return true;
    lock_line();
    line_state = DOWN;
    unlock_line();
    end_call(c);
    return false;
}
int32_t bc_net_line_state(void) {
    lock_line();
    int s = line_state;
    unlock_line();
    return s;
}
void bc_net_line_say(const uint8_t *text, size_t len) {
    Said *s = said(text, len, 0);
    if (!s) return;
    lock_line();
    bool ok = line_state != DOWN && spoken.count < MAX_SAID;
    if (ok) push(&spoken, s);
    unlock_line();
    if (!ok) free(s);
}
// The next message: its length, and when it came. -1 when there is none. `bc_net_line_take` has it.
int64_t bc_net_line_next(uint64_t *at) {
    lock_line();
    int64_t n = heard.first ? (int64_t)heard.first->len : -1;
    if (heard.first) *at = heard.first->at;
    unlock_line();
    return n;
}
void bc_net_line_take(uint8_t *out, size_t len) {
    lock_line();
    Said *s = pop(&heard);
    unlock_line();
    if (s && len >= s->len) memcpy(out, s->text, s->len);
    free(s);
}

// For the thread itself. -2 to hang up, -1 when there is nothing to say, and otherwise its length.
int64_t bc_net_line_due(uint32_t call, uint8_t *out, size_t len) {
    lock_line();
    bool over = call != line_call;
    Said *s = over ? NULL : pop(&spoken);
    unlock_line();
    if (over) return -2;
    if (!s) return -1;
    int64_t n = s->len <= len ? (int64_t)s->len : -1;
    if (n >= 0) memcpy(out, s->text, s->len);
    free(s);
    return n;
}
void bc_net_line_up(uint32_t call) {
    lock_line();
    if (call == line_call) line_state = UP;
    unlock_line();
}
void bc_net_line_heard(uint32_t call, const uint8_t *text, size_t len, uint64_t at) {
    Said *s = said(text, len, at);
    if (!s) return;
    lock_line();
    bool ok = call == line_call && heard.count < MAX_SAID;
    if (ok) push(&heard, s);
    unlock_line();
    if (!ok) free(s);
}

// Opens a link in the browser, or in the app that handles it. On the phones only their own hosts can:
// android/bridge.c and ios/main.m.
#if defined(__ANDROID__) || (defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
extern bool bitchord_open_url(const char *url);
extern bool bitchord_sign_in(void);
#else
// A desktop has no web page to show: the cookie is pasted there.
static bool bitchord_sign_in(void) { return false; }
#endif
#if defined(__ANDROID__) || (defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
#elif defined(_WIN32)
static bool bitchord_open_url(const char *url) { return (INT_PTR)ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL) > 32; }
#else
extern char **environ;
static void *reap(void *pid) { waitpid((pid_t)(intptr_t)pid, NULL, 0); return NULL; }
static bool bitchord_open_url(const char *url) {
#ifdef __APPLE__
    char *argv[] = {"open", (char *)url, NULL};
#else
    char *argv[] = {"xdg-open", (char *)url, NULL};
#endif
    pid_t pid;
    if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) != 0) return false;
    pthread_t t;
    if (pthread_create(&t, NULL, reap, (void *)(intptr_t)pid) == 0) pthread_detach(t);
    return true;
}
#endif
bool bc_net_open(const uint8_t *url, size_t len) {
    char *c = copy(url, len);
    // Nothing but a web address goes to the system.
    bool ok = c && strncmp(c, "https://", 8) == 0 && strlen(c) == len && bitchord_open_url(c);
    free(c);
    return ok;
}
bool bc_net_sign_in(void) { return bitchord_sign_in(); }
#endif
