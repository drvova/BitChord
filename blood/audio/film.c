// The moving covers' decoder: Android's own through java/, and on a Linux or a Mac desktop the `ffmpeg` program where it is
// installed. BitChord doesn't bring one, so without it, and on Windows, the covers stand still.
#if defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__) && !defined(__OBJC__)
// iOS has it in `ios/film.m`.
typedef int bc_audio_in_film_m;
#elif defined(_WIN32)
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
bool bc_audio_film_can(void) { return false; }
void bc_audio_film_close(void) {}
bool bc_audio_film_open(const uint8_t *path, size_t len) { (void)path; (void)len; return false; }
int32_t bc_audio_film_look(int64_t *wait) { *wait = 1000; return -1; }
bool bc_audio_film_take(uint8_t *out, size_t len) { (void)out; (void)len; return false; }
bool bc_audio_clip_open(uint32_t wide, uint32_t high) { (void)wide; (void)high; return false; }
void bc_audio_clip_clock(int64_t song, int32_t pace) { (void)song; (void)pace; }
bool bc_audio_clip_feed(const uint8_t *path, size_t len, int64_t from, int64_t to) { (void)path; (void)len; (void)from; (void)to; return false; }
#else
#define _GNU_SOURCE
#include "film.h"

#ifdef __ANDROID__
// In android/bridge.c: starts `Film.java`, whose thread calls the ones under it.
extern bool bitchord_film(uint32_t id, const char *path);
static bool film_can(void) { return true; }
static bool film_start(uint32_t id, const char *path) { return bitchord_film(id, path); }

// What the thread that asks draws on.
static _Thread_local uint8_t *back;
int bitchord_film_wanted(uint32_t id) { return film_wanted(id); }
int bitchord_clip_next(uint32_t id, char path[CLIP_PATH], int64_t *from) { return clip_next(id, path, from); }
int bitchord_clip_when(uint32_t id, int64_t at) { return clip_when(id, at); }
// The thread's last word: it is over, or there is no going on.
void bitchord_film_end(uint32_t id, bool lost) {
    if (lost) film_lose(id);
    free(back);
    back = NULL;
}
// A picture as `Image` has it: `room` is how many bytes there are of each plane. False when they don't hold it.
bool bitchord_film_picture(uint32_t id, const uint8_t *const plane[3], const size_t room[3], const int32_t row[3], const int32_t step[3],
                           int32_t left, int32_t top, int32_t width, int32_t height, bool sd, bool full, int64_t next) {
    if (left < 0 || top < 0 || width < 16 || height < 16 || width > 8192 || height > 8192 || left > 8192 || top > 8192) return false;
    for (int i = 0; i < 3; i++) {
        if (!plane[i] || row[i] < 1 || step[i] < 1 || step[i] > 8) return false;
        uint32_t half = i > 0;
        uint32_t from = (uint32_t)left >> half, down = (uint32_t)top >> half, across = ((uint32_t)(left + width) + half) / (1 + half) - from, rows = ((uint32_t)(top + height) + half) / (1 + half) - down;
        if (film_reach(from, across, down, rows, (size_t)row[i], (size_t)step[i]) > room[i]) return false;
    }
    if (row[1] != row[2] || step[1] != step[2]) return false;
    if (!back && !(back = malloc((size_t)FILM_SIDE * FILM_SIDE * 4))) return false;
    FilmYuv in = {plane[0], plane[1], plane[2], (size_t)row[0], (size_t)step[0], (size_t)row[1], (size_t)step[1], (uint32_t)left, (uint32_t)top, (uint32_t)width, (uint32_t)height, sd, full};
    uint32_t across, down;
    if (!film_fit(id, &in, back, &across, &down)) return false;
    film_show(id, &back, across, down, film_now() + next);
    return back != NULL;
}

#else
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;

// Most of these films have 24 pictures a second. The size is fixed, because nothing says it before the first.
enum { ROLL_SIDE = 720, ROLL_BYTES = ROLL_SIDE * ROLL_SIDE * 4 };
_Static_assert(ROLL_SIDE <= FILM_SIDE, "a picture has to fit");
#define ROLL_LOOK "crop='min(iw,ih)':'min(iw,ih)',scale=720:720,fps=24"

static const char *film_program(void) {
    static char found[1024];
    if (found[0]) return found;
    // An app started from the Mac's Finder isn't told of the last two.
    char all[8192];
    const char *path = getenv("PATH");
    snprintf(all, sizeof all, "%.8000s:/usr/local/bin:/opt/homebrew/bin", path ? path : "/usr/bin:/bin");
    char *rest = all;
    for (char *dir; (dir = strsep(&rest, ":"));) {
        if (dir[0] != '/') continue;
        char one[sizeof found];
        if ((size_t)snprintf(one, sizeof one, "%s/ffmpeg", dir) < sizeof one && access(one, X_OK) == 0) { memcpy(found, one, sizeof one); return found; }
    }
    return NULL;
}
static bool film_can(void) { return film_program() != NULL; }

typedef struct { uint32_t id; char *path; } Roll;

static pid_t film_run(const char *path, const char *look, bool again, int *from) {
    const char *program = film_program();
    int ends[2];
    if (!program || pipe(ends) != 0) return -1;
    fcntl(ends[0], F_SETFD, FD_CLOEXEC);
    fcntl(ends[1], F_SETFD, FD_CLOEXEC);
    posix_spawn_file_actions_t what;
    posix_spawn_file_actions_init(&what);
    posix_spawn_file_actions_addopen(&what, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&what, ends[1], 1);
    posix_spawn_file_actions_addopen(&what, 2, "/dev/null", O_WRONLY, 0);
    // The file came from somewhere, and may lead nowhere else.
    char *const args[] = {"ffmpeg", "-nostdin", "-loglevel", "quiet", "-threads", "2", "-protocol_whitelist", "file,pipe", "-stream_loop", again ? "-1" : "0", "-i", (char *)path,
                          "-an", "-sn", "-dn", "-vf", (char *)look, "-pix_fmt", "rgba", "-f", "rawvideo", "pipe:1", NULL};
    pid_t pid = -1;
    if (posix_spawn(&pid, program, &what, NULL, args, environ) != 0) pid = -1;
    posix_spawn_file_actions_destroy(&what);
    close(ends[1]);
    if (pid < 0) close(ends[0]); else *from = ends[0];
    return pid;
}

static void *film_thread(void *p) {
    Roll *me = p;
    int from = -1;
    pid_t pid = film_run(me->path, ROLL_LOOK, true, &from);
    uint8_t *back = malloc((size_t)FILM_SIDE * FILM_SIDE * 4);
    size_t have = 0;
    // In 24ths of a second from `start`.
    int64_t start = film_now(), shown = 0;
    int want = 1;
    while (pid > 0 && back && (want = film_wanted(me->id)) >= 0) {
        if (!want) { film_sleep(30); start = film_now(); shown = 0; continue; }
        if (have < ROLL_BYTES) {
            struct pollfd wait = {from, POLLIN, 0};
            if (poll(&wait, 1, 50) == 0) continue;
            ssize_t n = read(from, back + have, ROLL_BYTES - have);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            have += (size_t)n;
            continue;
        }
        int64_t now = film_now(), at = start + shown * 1000 / 24;
        // One that took too long moves all that follow.
        if (now - at > 100) { start = now; shown = 0; at = now; }
        if (at > now) { film_sleep(at - now); continue; }
        shown++;
        film_show(me->id, &back, ROLL_SIDE, ROLL_SIDE, start + shown * 1000 / 24);
        have = 0;
    }
    if (want >= 0) film_lose(me->id);
    if (pid > 0) {
        close(from);
        kill(pid, SIGKILL);
        waitpid(pid, NULL, 0);
    }
    free(back);
    free(me->path);
    free(me);
    return NULL;
}
// The pieces of a music video, a run of the program for each. The next one starts while the last is still on, as that takes a moment.
typedef struct { pid_t pid; int from; int64_t at, shown; } Reel;
static void reel_end(Reel *r) {
    if (r->pid <= 0) return;
    close(r->from);
    kill(r->pid, SIGKILL);
    waitpid(r->pid, NULL, 0);
    r->pid = 0;
}
static void reel_start(uint32_t id, const char *look, Reel *r) {
    char path[CLIP_PATH];
    if (r->pid > 0 || clip_next(id, path, &r->at) <= 0) return;
    r->shown = 0;
    r->pid = film_run(path, look, false, &r->from);
}
static void *clip_thread(void *p) {
    Roll *me = p;
    pthread_mutex_lock(&film.lock);
    uint32_t wide = film.want_wide, high = film.want_high;
    pthread_mutex_unlock(&film.lock);
    char look[96];
    snprintf(look, sizeof look, "scale=%u:%u,fps=24", wide, high);
    size_t need = (size_t)wide * high * 4, have = 0;
    uint8_t *back = malloc((size_t)FILM_SIDE * FILM_SIDE * 4);
    Reel now = {0}, then = {0};
    while (back && film_wanted(me->id) >= 0) {
        if (now.pid <= 0) { now = then; then = (Reel){0}; have = 0; }
        if (now.pid <= 0) reel_start(me->id, look, &now);
        if (now.pid <= 0) { film_sleep(20); continue; }
        if (now.shown > 24) reel_start(me->id, look, &then);
        if (have < need) {
            struct pollfd wait = {now.from, POLLIN, 0};
            if (poll(&wait, 1, 50) == 0) continue;
            ssize_t n = read(now.from, back + have, need - have);
            if (n < 0 && errno == EINTR) continue;
            // This piece is over, or couldn't be read, and then the next one may be.
            if (n <= 0) reel_end(&now); else have += (size_t)n;
            continue;
        }
        int when = clip_when(me->id, now.at + now.shown++ * 1000 / 24);
        if (when > 0) film_show(me->id, &back, wide, high, film_now() + 1000 / 24);
        have = 0;
    }
    reel_end(&now);
    reel_end(&then);
    free(back);
    free(me->path);
    free(me);
    return NULL;
}
static bool film_start(uint32_t id, const char *path) {
    if (!film_can()) return false;
    Roll *me = malloc(sizeof *me);
    if (me) *me = (Roll){id, strdup(path)};
    pthread_t thread;
    if (!me || !me->path || pthread_create(&thread, NULL, *path ? film_thread : clip_thread, me) != 0) {
        if (me) free(me->path);
        free(me);
        return false;
    }
    pthread_detach(thread);
    return true;
}
#endif
#endif
