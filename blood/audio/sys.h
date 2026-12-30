// The little that the casts and the films ask of the system, under the names that everybody but Windows has for it:
// a lock, a thread, the time and sockets. Before anything else, for `winsock2.h` has to come before `windows.h`.
#pragma once
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

typedef SRWLOCK sys_lock;
#define SYS_LOCK_NEW SRWLOCK_INIT
static inline void sys_lock_take(sys_lock *l) { AcquireSRWLockExclusive(l); }
static inline void sys_lock_drop(sys_lock *l) { ReleaseSRWLockExclusive(l); }

typedef struct { void *(*run)(void *); void *arg; } SysThread;
static DWORD WINAPI sys_thread_in(void *p) {
    SysThread t = *(SysThread *)p;
    free(p);
    t.run(t.arg);
    return 0;
}
// A thread nobody waits for, with room for `stack` bytes, or 0 for what is usual.
static inline bool sys_thread(void *(*run)(void *), void *arg, size_t stack) {
    SysThread *t = (SysThread *)malloc(sizeof *t);
    if (!t) return false;
    t->run = run;
    t->arg = arg;
    HANDLE h = CreateThread(NULL, stack, sys_thread_in, t, stack ? STACK_SIZE_PARAM_IS_A_RESERVATION : 0, NULL);
    if (h) CloseHandle(h); else free(t);
    return h != NULL;
}

static inline int64_t sys_now(void) {
    LARGE_INTEGER n, each;
    QueryPerformanceCounter(&n);
    QueryPerformanceFrequency(&each);
    return n.QuadPart / each.QuadPart * 1000 + n.QuadPart % each.QuadPart * 1000 / each.QuadPart;
}
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 2
#endif
// `Sleep` counts in 64ths of a second, too coarse for pictures.
static inline void sys_sleep(int64_t ms) {
    if (ms <= 0) return;
    HANDLE t = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    LARGE_INTEGER due;
    due.QuadPart = -ms * 10000;
    if (t && SetWaitableTimer(t, &due, 0, NULL, NULL, FALSE)) WaitForSingleObject(t, INFINITE); else Sleep((DWORD)ms);
    if (t) CloseHandle(t);
}
static inline bool sys_random(uint8_t *out, size_t n) { return BCryptGenRandom(NULL, out, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0; }

// Sockets. Windows' are handles, which fit in 32 bits, and are numbers here as elsewhere: -1 is none.
static inline bool net_can(void) {
    static volatile LONG up;
    WSADATA about;
    // Once more does no harm, should two come at the same time.
    if (!up && WSAStartup(MAKEWORD(2, 2), &about) == 0) InterlockedExchange(&up, 1);
    return up != 0;
}
static inline int net_socket(int kind) {
    SOCKET s = net_can() ? WSASocketW(AF_INET, kind, 0, NULL, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT) : INVALID_SOCKET;
    return s == INVALID_SOCKET ? -1 : (int)s;
}
static inline int net_accept(int fd) { SOCKET s = accept((SOCKET)fd, NULL, NULL); return s == INVALID_SOCKET ? -1 : (int)s; }
static inline void net_shut(int fd) { closesocket((SOCKET)fd); }
static inline int64_t net_recv(int fd, void *b, size_t n) { return recv((SOCKET)fd, (char *)b, n > 1 << 30 ? 1 << 30 : (int)n, 0); }
static inline int64_t net_send(int fd, const void *b, size_t n) { return send((SOCKET)fd, (const char *)b, n > 1 << 30 ? 1 << 30 : (int)n, 0); }
static inline bool net_again(void) { return WSAGetLastError() == WSAEWOULDBLOCK; }
static inline bool net_broken(void) { return WSAGetLastError() == WSAEINTR; }
static inline bool net_coming(void) { return WSAGetLastError() == WSAEWOULDBLOCK; }
static inline void net_free_running(int fd) { u_long on = 1; ioctlsocket((SOCKET)fd, FIONBIO, &on); }
static inline void net_patience(int fd, int ms) {
    DWORD wait = (DWORD)ms;
    setsockopt((SOCKET)fd, SOL_SOCKET, SO_RCVTIMEO, (const char *)&wait, sizeof wait);
    setsockopt((SOCKET)fd, SOL_SOCKET, SO_SNDTIMEO, (const char *)&wait, sizeof wait);
}
static inline void net_prompt(int fd) { int on = 1; setsockopt((SOCKET)fd, IPPROTO_TCP, TCP_NODELAY, (const char *)&on, sizeof on); }
static inline int net_trouble(int fd) { int bad = 0, n = sizeof bad; return getsockopt((SOCKET)fd, SOL_SOCKET, SO_ERROR, (char *)&bad, &n) ? -1 : bad; }
// Whether it can be read from, or written to, within `ms`. Also when it is broken, which the next call then says.
static inline int net_poll(int fd, bool out, int ms) {
    WSAPOLLFD p = { (SOCKET)fd, (SHORT)(out ? POLLWRNORM : POLLRDNORM), 0 };
    return WSAPoll(&p, 1, ms);
}
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

typedef pthread_mutex_t sys_lock;
#define SYS_LOCK_NEW PTHREAD_MUTEX_INITIALIZER
static inline void sys_lock_take(sys_lock *l) { pthread_mutex_lock(l); }
static inline void sys_lock_drop(sys_lock *l) { pthread_mutex_unlock(l); }
static inline bool sys_thread(void *(*run)(void *), void *arg, size_t stack) {
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (stack) pthread_attr_setstacksize(&a, stack);
    bool ok = pthread_create(&t, &a, run, arg) == 0;
    pthread_attr_destroy(&a);
    return ok;
}
static inline int64_t sys_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static inline void sys_sleep(int64_t ms) {
    if (ms > 0) nanosleep(&(struct timespec){ms / 1000, ms % 1000 * 1000000}, NULL);
}
static inline bool sys_random(uint8_t *out, size_t n) {
    FILE *f = fopen("/dev/urandom", "rb");
    bool ok = f && fread(out, 1, n, f) == n;
    if (f) fclose(f);
    return ok;
}

// One that writes to a socket which is closed is told so, and not ended.
static inline int net_quiet(int fd) {
    if (fd < 0) return -1;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &(int){1}, sizeof(int));
#endif
    return fd;
}
static inline int net_socket(int kind) { return net_quiet(socket(AF_INET, kind, 0)); }
static inline int net_accept(int fd) { return net_quiet(accept(fd, NULL, NULL)); }
static inline void net_shut(int fd) { close(fd); }
static inline int64_t net_recv(int fd, void *b, size_t n) { return recv(fd, b, n, 0); }
static inline int64_t net_send(int fd, const void *b, size_t n) {
#ifdef MSG_NOSIGNAL
    return send(fd, b, n, MSG_NOSIGNAL);
#else
    return send(fd, b, n, 0);
#endif
}
static inline bool net_again(void) { return errno == EAGAIN || errno == EWOULDBLOCK; }
static inline bool net_broken(void) { return errno == EINTR; }
static inline bool net_coming(void) { return errno == EINPROGRESS; }
static inline void net_free_running(int fd) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK); }
static inline void net_patience(int fd, int ms) {
    struct timeval wait = { ms / 1000, ms % 1000 * 1000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait);
}
static inline void net_prompt(int fd) { setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &(int){1}, sizeof(int)); }
static inline int net_trouble(int fd) { int bad = 0; socklen_t n = sizeof bad; return getsockopt(fd, SOL_SOCKET, SO_ERROR, &bad, &n) ? -1 : bad; }
static inline int net_poll(int fd, bool out, int ms) {
    struct pollfd p = { fd, (short)(out ? POLLOUT : POLLIN), 0 };
    return poll(&p, 1, ms);
}
#endif
