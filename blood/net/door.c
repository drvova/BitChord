// The door for a BitChord on a computer of the same network: a socket that listens, and what comes in and goes out through
// it. Nothing here waits, so the app asks from its own tick; who may come in and what is said is in knock.blood.
#if defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__) && !defined(__OBJC__)
// On iOS this is compiled with the host: see ios/net.m.
typedef int bc_net_door_is_in_the_host;
#else
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef _WIN32
// The BitChord for Windows is on the other side of it.
uint32_t bc_net_door_open(uint32_t port, const uint8_t *name, size_t name_len, const uint8_t *id, size_t id_len) { return 0; }
void bc_net_door_shut(void) {}
uint32_t bc_net_door_next(void) { return 0; }
int64_t bc_net_door_read(uint32_t guest, uint8_t *out, size_t len) { return -1; }
int64_t bc_net_door_write(uint32_t guest, const uint8_t *data, size_t len) { return -1; }
void bc_net_door_close(uint32_t guest) {}
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
#ifdef __APPLE__
// It tells the network by itself who is here. Elsewhere the shell does that, or the computer has to look at every address.
#include <dns_sd.h>
static DNSServiceRef door_sign;
#endif

enum { DOOR_GUESTS = 6 };
static int door_fd = -1, door_guest[DOOR_GUESTS] = {-1, -1, -1, -1, -1, -1};

static void door_ready(int fd) {
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
}
static int door_listen(uint32_t port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    door_ready(fd);
    // Its own old connections may linger; another app that has the port keeps it.
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &(int){1}, sizeof(int));
    struct sockaddr_in me = {.sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr.s_addr = htonl(INADDR_ANY)};
    if (bind(fd, (struct sockaddr *)&me, sizeof me) == 0 && listen(fd, DOOR_GUESTS) == 0) return fd;
    close(fd);
    return -1;
}

void bc_net_door_close(uint32_t guest) {
    if (guest < 1 || guest > DOOR_GUESTS || door_guest[guest - 1] < 0) return;
    close(door_guest[guest - 1]);
    door_guest[guest - 1] = -1;
}
void bc_net_door_shut(void) {
    for (uint32_t i = 1; i <= DOOR_GUESTS; i++) bc_net_door_close(i);
    if (door_fd >= 0) close(door_fd);
    door_fd = -1;
#ifdef __APPLE__
    if (door_sign) DNSServiceRefDeallocate(door_sign);
    door_sign = NULL;
#endif
}

// Listens at `port`, or at any other when that is taken. Which one it is, or 0. `name` and `id` are for the network to see.
uint32_t bc_net_door_open(uint32_t port, const uint8_t *name, size_t name_len, const uint8_t *id, size_t id_len) {
    bc_net_door_shut();
    door_fd = door_listen(port);
    if (door_fd < 0) door_fd = door_listen(0);
    if (door_fd < 0) return 0;
    struct sockaddr_in me;
    socklen_t n = sizeof me;
    if (getsockname(door_fd, (struct sockaddr *)&me, &n) != 0) { bc_net_door_shut(); return 0; }
#ifdef __APPLE__
    // At most 63 bytes, and no half letters.
    char called[64], text[80];
    size_t len = name_len < 63 ? name_len : 63;
    while (len > 0 && len < name_len && (name[len] & 0xC0) == 0x80) len--;
    memcpy(called, name, len);
    called[len] = 0;
    int m = snprintf(text, sizeof text, "%cid=%.*s%cv=1%cplatform=android", (char)(3 + (id_len < 32 ? id_len : 32)), (int)(id_len < 32 ? id_len : 32), (const char *)id, 3, 12);
    if (DNSServiceRegister(&door_sign, 0, 0, called, "_bitchord._tcp", NULL, NULL, me.sin_port, (uint16_t)m, text, NULL, NULL) != kDNSServiceErr_NoError) door_sign = NULL;
#else
    (void)name; (void)name_len; (void)id; (void)id_len;
#endif
    return ntohs(me.sin_port);
}

// Somebody new, as a number, or 0.
uint32_t bc_net_door_next(void) {
    if (door_fd < 0) return 0;
    int fd = accept(door_fd, NULL, NULL);
    if (fd < 0) return 0;
    for (uint32_t i = 0; i < DOOR_GUESTS; i++) {
        if (door_guest[i] >= 0) continue;
        door_ready(fd);
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &(int){1}, sizeof(int));
#ifdef SO_NOSIGPIPE
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &(int){1}, sizeof(int));
#endif
        door_guest[i] = fd;
        return i + 1;
    }
    close(fd);
    return 0;
}

// How much came, 0 for nothing yet, and -1 when they are gone.
int64_t bc_net_door_read(uint32_t guest, uint8_t *out, size_t len) {
    if (guest < 1 || guest > DOOR_GUESTS || door_guest[guest - 1] < 0) return -1;
    ssize_t n = recv(door_guest[guest - 1], out, len, 0);
    if (n > 0) return n;
    return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? 0 : -1;
}
// How much of it went out, which may be nothing, and -1 when they are gone.
int64_t bc_net_door_write(uint32_t guest, const uint8_t *data, size_t len) {
    if (guest < 1 || guest > DOOR_GUESTS || door_guest[guest - 1] < 0) return -1;
    ssize_t n = send(door_guest[guest - 1], data, len, MSG_NOSIGNAL);
    if (n >= 0) return n;
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? 0 : -1;
}
#endif
#endif
