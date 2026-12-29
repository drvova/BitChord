// A short film without its sound, for the moving covers: a thread of the system's own decoder hands its pictures over
// here, one at a time, and the window takes them when it gets round to it. Who decodes is in `film.c`, `Film.java` and `ios/film.m`.
// Nothing is decoded that nobody looks at: when the window stops asking, hidden or paused, the thread waits.
#pragma once
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { FILM_SIDE = 768, FILM_UNSEEN_MS = 400 };

static struct {
    pthread_mutex_t lock;
    uint32_t id, last;  // the film that rolls, 0 for none, and the number given out last
    bool lost, fresh;
    uint8_t *front;     // `side` by `side` pixels, RGBA
    uint32_t side;
    int64_t looked, due;
} film = {.lock = PTHREAD_MUTEX_INITIALIZER};

static int64_t film_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static void film_sleep(int64_t ms) {
    if (ms > 0) nanosleep(&(struct timespec){ms / 1000, ms % 1000 * 1000000}, NULL);
}

// For the threads. 1 to go on, 0 to wait, and -1 when the film is over.
static int film_wanted(uint32_t id) {
    pthread_mutex_lock(&film.lock);
    int want = film.id != id ? -1 : film_now() - film.looked < FILM_UNSEEN_MS;
    pthread_mutex_unlock(&film.lock);
    return want;
}
static void film_lose(uint32_t id) {
    pthread_mutex_lock(&film.lock);
    if (film.id == id) film.lost = true;
    pthread_mutex_unlock(&film.lock);
}
// Puts `*back` in front and gives the thread the old one to draw on. The next picture comes at `due`.
static void film_show(uint32_t id, uint8_t **back, uint32_t side, int64_t due) {
    pthread_mutex_lock(&film.lock);
    if (film.id == id) {
        uint8_t *old = film.front;
        // Always as large as the largest, so they can change places.
        film.front = *back;
        *back = old;
        film.side = side;
        film.fresh = true;
        film.due = due;
    }
    pthread_mutex_unlock(&film.lock);
    if (!*back) *back = malloc((size_t)FILM_SIDE * FILM_SIDE * 4);
}

// A decoded picture: planes with their strides, in rows and between two values.
typedef struct {
    const uint8_t *y, *u, *v;
    size_t y_row, y_step, uv_row, uv_step;
    uint32_t left, top, width, height;  // the part that is to be seen
    bool sd, full;                      // the colours of BT.601 instead of 709, and of 0 to 255 instead of 16 to 235
} FilmYuv;

// How many bytes of each plane `film_square` may read.
static inline size_t film_reach(uint32_t from, uint32_t count, uint32_t top, uint32_t rows, size_t row, size_t step) {
    return ((size_t)top + rows - 1) * row + ((size_t)from + count - 1) * step + 1;
}

// The square in the middle, made smaller when it is more than FILM_SIDE: its side, or 0.
static uint32_t film_square(const FilmYuv *in, uint8_t *out) {
    uint32_t crop = (in->width < in->height ? in->width : in->height) & ~1u;
    if (crop < 16 || crop > 8192 || !out) return 0;
    uint32_t side = crop < FILM_SIDE ? crop : FILM_SIDE;
    uint32_t left = in->left + (in->width - crop) / 2, top = in->top + (in->height - crop) / 2;
    // In 256ths and 65536ths.
    int32_t scale = in->full ? 256 : 298, floor = in->full ? 0 : 16;
    int32_t rv = in->sd ? (in->full ? 359 : 409) : in->full ? 403 : 459, gu = in->sd ? (in->full ? 88 : 100) : in->full ? 48 : 55;
    int32_t gv = in->sd ? (in->full ? 183 : 208) : in->full ? 120 : 136, bu = in->sd ? (in->full ? 454 : 516) : in->full ? 475 : 541;
    uint32_t step = (uint32_t)(((uint64_t)crop << 16) / side);
    uint8_t luma[FILM_SIDE], cb[FILM_SIDE], cr[FILM_SIDE];
    for (uint32_t row = 0; row < side; row++) {
        uint64_t fy = (uint64_t)row * step + step / 2;
        fy = fy > 32768 ? fy - 32768 : 0;
        uint32_t y0 = (uint32_t)(fy >> 16), down = (uint32_t)(fy >> 8 & 255), y1 = y0 + 1 < crop ? y0 + 1 : y0;
        const uint8_t *a = in->y + (top + y0) * in->y_row + left * in->y_step, *b = in->y + (top + y1) * in->y_row + left * in->y_step;
        size_t uv = (top + y0) / 2 * in->uv_row;
        if (side == crop) {
            if (in->y_step == 1) memcpy(luma, a, side);
            else for (uint32_t x = 0; x < side; x++) luma[x] = a[x * in->y_step];
            for (uint32_t x = 0; x < side; x++) {
                size_t at = uv + (left + x) / 2 * in->uv_step;
                cb[x] = in->u[at];
                cr[x] = in->v[at];
            }
        } else {
            for (uint32_t x = 0; x < side; x++) {
                uint32_t fx = x * step + step / 2;
                fx = fx > 32768 ? fx - 32768 : 0;
                uint32_t x0 = fx >> 16, over = fx >> 8 & 255, x1 = x0 + 1 < crop ? x0 + 1 : x0;
                uint32_t up = a[x0 * in->y_step] * (256 - over) + a[x1 * in->y_step] * over, low = b[x0 * in->y_step] * (256 - over) + b[x1 * in->y_step] * over;
                luma[x] = (uint8_t)((up * (256 - down) + low * down) >> 16);
                size_t at = uv + (left + x0) / 2 * in->uv_step;
                cb[x] = in->u[at];
                cr[x] = in->v[at];
            }
        }
        uint8_t *to = out + (size_t)row * side * 4;
        for (uint32_t x = 0; x < side; x++) {
            int32_t light = (luma[x] - floor) * scale + 128, u = cb[x] - 128, v = cr[x] - 128;
            int32_t r = (light + rv * v) >> 8, g = (light - gu * u - gv * v) >> 8, bl = (light + bu * u) >> 8;
            to[x * 4] = (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : r);
            to[x * 4 + 1] = (uint8_t)(g < 0 ? 0 : g > 255 ? 255 : g);
            to[x * 4 + 2] = (uint8_t)(bl < 0 ? 0 : bl > 255 ? 255 : bl);
            to[x * 4 + 3] = 255;
        }
    }
    return side;
}

// By each system: whether it can, and to start a thread for a file.
static bool film_can(void);
static bool film_start(uint32_t id, const char *path);

bool bc_audio_film_can(void) { return film_can(); }
void bc_audio_film_close(void) {
    pthread_mutex_lock(&film.lock);
    film.id = 0;
    film.fresh = film.lost = false;
    pthread_mutex_unlock(&film.lock);
}
// Starts a film over and over again, in place of the one before.
bool bc_audio_film_open(const uint8_t *path, size_t len) {
    char *name = malloc(len + 1);
    if (!name) return false;
    memcpy(name, path, len);
    name[len] = 0;
    pthread_mutex_lock(&film.lock);
    if (++film.last == 0) film.last = 1;
    uint32_t id = film.id = film.last;
    film.fresh = film.lost = false;
    film.looked = film.due = film_now();
    pthread_mutex_unlock(&film.lock);
    bool ok = strlen(name) == len && film_start(id, name);
    free(name);
    if (!ok) bc_audio_film_close();
    return ok;
}
// The side of a picture that wasn't taken yet, 0 when there is none, or -1 when there won't be. `wait` is in how many
// milliseconds to ask again.
int32_t bc_audio_film_look(int64_t *wait) {
    pthread_mutex_lock(&film.lock);
    int64_t now = film_now(), left = film.due - now;
    film.looked = now;
    int32_t side = !film.id || film.lost ? -1 : film.fresh ? (int32_t)film.side : 0;
    // One that is late is asked for often, but not for as long as it takes to start.
    *wait = left > 100 ? 100 : left > 1 ? left + 1 : left > -100 ? 4 : 30;
    pthread_mutex_unlock(&film.lock);
    return side;
}
bool bc_audio_film_take(uint8_t *out, size_t len) {
    pthread_mutex_lock(&film.lock);
    bool ok = film.id && film.fresh && film.front && len == (size_t)film.side * film.side * 4;
    if (ok) memcpy(out, film.front, len);
    film.fresh = false;
    pthread_mutex_unlock(&film.lock);
    return ok;
}
