// A short film without its sound, for the moving covers: a thread of the system's own decoder hands its pictures over
// here, one at a time, and the window takes them when it gets round to it. Who decodes is in `film.c`, `Film.java` and `ios/film.m`.
// Nothing is decoded that nobody looks at: when the window stops asking, hidden or paused, the thread waits.
// A music video goes the same way, except that it comes in pieces, a file each, and keeps the song's time: `clip`.
#pragma once
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { FILM_SIDE = 768, FILM_UNSEEN_MS = 400, CLIP_PIECES = 8, CLIP_PATH = 1024, CLIP_LATE_MS = 120 };

static struct {
    pthread_mutex_t lock;
    uint32_t id, last;  // the film that rolls, 0 for none, and the number given out last
    bool lost, fresh;
    uint8_t *front;     // `wide` by `high` pixels, RGBA
    uint32_t wide, high;
    int64_t looked, due;
    bool clip;
    uint32_t want_wide, want_high;  // a clip's size, as it is to be shown
    struct { char path[CLIP_PATH]; int64_t from, to; } piece[CLIP_PIECES];
    uint32_t pieces;
    int64_t song, since;  // the song was at `song` when it was `since`, and goes at `pace` hundredths
    int32_t pace;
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
static void film_show(uint32_t id, uint8_t **back, uint32_t wide, uint32_t high, int64_t due) {
    pthread_mutex_lock(&film.lock);
    if (film.id == id) {
        uint8_t *old = film.front;
        // Always as large as the largest, so they can change places.
        film.front = *back;
        *back = old;
        film.wide = wide;
        film.high = high;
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

// The square in the middle, or the whole of a clip, made smaller when it is more than FILM_SIDE: false when it can't be.
static bool film_fit(uint32_t id, const FilmYuv *in, uint8_t *out, uint32_t *wide, uint32_t *high) {
    uint32_t across = in->width & ~1u, down_all = in->height & ~1u;
    pthread_mutex_lock(&film.lock);
    bool clip = film.id == id && film.clip;
    pthread_mutex_unlock(&film.lock);
    if (!clip) across = down_all = across < down_all ? across : down_all;
    if (across < 16 || down_all < 16 || across > 8192 || down_all > 8192 || !out) return false;
    uint32_t most = across > down_all ? across : down_all, w = across, h = down_all;
    if (most > FILM_SIDE) {
        w = (uint32_t)((uint64_t)across * FILM_SIDE / most);
        h = (uint32_t)((uint64_t)down_all * FILM_SIDE / most);
        if (w < 1 || h < 1) return false;
    }
    uint32_t left = in->left + (in->width - across) / 2, top = in->top + (in->height - down_all) / 2;
    // In 256ths and 65536ths.
    int32_t scale = in->full ? 256 : 298, floor = in->full ? 0 : 16;
    int32_t rv = in->sd ? (in->full ? 359 : 409) : in->full ? 403 : 459, gu = in->sd ? (in->full ? 88 : 100) : in->full ? 48 : 55;
    int32_t gv = in->sd ? (in->full ? 183 : 208) : in->full ? 120 : 136, bu = in->sd ? (in->full ? 454 : 516) : in->full ? 475 : 541;
    uint32_t step = (uint32_t)(((uint64_t)across << 16) / w), step_down = (uint32_t)(((uint64_t)down_all << 16) / h);
    uint8_t luma[FILM_SIDE], cb[FILM_SIDE], cr[FILM_SIDE];
    for (uint32_t row = 0; row < h; row++) {
        uint64_t fy = (uint64_t)row * step_down + step_down / 2;
        fy = fy > 32768 ? fy - 32768 : 0;
        uint32_t y0 = (uint32_t)(fy >> 16), down = (uint32_t)(fy >> 8 & 255), y1 = y0 + 1 < down_all ? y0 + 1 : y0;
        const uint8_t *a = in->y + (top + y0) * in->y_row + left * in->y_step, *b = in->y + (top + y1) * in->y_row + left * in->y_step;
        size_t uv = (top + y0) / 2 * in->uv_row;
        if (w == across) {
            if (in->y_step == 1) memcpy(luma, a, w);
            else for (uint32_t x = 0; x < w; x++) luma[x] = a[x * in->y_step];
            for (uint32_t x = 0; x < w; x++) {
                size_t at = uv + (left + x) / 2 * in->uv_step;
                cb[x] = in->u[at];
                cr[x] = in->v[at];
            }
        } else {
            for (uint32_t x = 0; x < w; x++) {
                uint64_t fx = (uint64_t)x * step + step / 2;
                fx = fx > 32768 ? fx - 32768 : 0;
                uint32_t x0 = (uint32_t)(fx >> 16), over = (uint32_t)(fx >> 8 & 255), x1 = x0 + 1 < across ? x0 + 1 : x0;
                uint32_t up = a[x0 * in->y_step] * (256 - over) + a[x1 * in->y_step] * over, low = b[x0 * in->y_step] * (256 - over) + b[x1 * in->y_step] * over;
                luma[x] = (uint8_t)((up * (256 - down) + low * down) >> 16);
                size_t at = uv + (left + x0) / 2 * in->uv_step;
                cb[x] = in->u[at];
                cr[x] = in->v[at];
            }
        }
        uint8_t *to = out + (size_t)row * w * 4;
        for (uint32_t x = 0; x < w; x++) {
            int32_t light = (luma[x] - floor) * scale + 128, u = cb[x] - 128, v = cr[x] - 128;
            int32_t r = (light + rv * v) >> 8, g = (light - gu * u - gv * v) >> 8, bl = (light + bu * u) >> 8;
            to[x * 4] = (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : r);
            to[x * 4 + 1] = (uint8_t)(g < 0 ? 0 : g > 255 ? 255 : g);
            to[x * 4 + 2] = (uint8_t)(bl < 0 ? 0 : bl > 255 ? 255 : bl);
            to[x * 4 + 3] = 255;
        }
    }
    *wide = w;
    *high = h;
    return true;
}

// Where the song is, in milliseconds. With the lock.
static int64_t clip_song(void) { return film.song + (film_now() - film.since) * film.pace / 100; }
// For a clip's thread: the next piece to decode and where in the song it begins. 0 when none is here yet, and -1 when it is over.
static int clip_next(uint32_t id, char path[CLIP_PATH], int64_t *from) {
    pthread_mutex_lock(&film.lock);
    int got = film.id == id ? 0 : -1;
    // One the song is past is no use, unless it is all there is.
    while (!got && film.pieces > 0) {
        bool past = film.piece[0].to <= clip_song() && film.pieces > 1;
        if (!past) {
            memcpy(path, film.piece[0].path, CLIP_PATH);
            *from = film.piece[0].from;
            got = 1;
        }
        memmove(film.piece, film.piece + 1, --film.pieces * sizeof film.piece[0]);
    }
    pthread_mutex_unlock(&film.lock);
    return got;
}
// And for a picture that belongs at `at`: waits until then. 1 to show it, 0 when it is too late for it, -1 when it is over.
static int clip_when(uint32_t id, int64_t at) {
    for (;;) {
        int want = film_wanted(id);
        if (want < 0) return -1;
        if (!want) { film_sleep(30); continue; }
        pthread_mutex_lock(&film.lock);
        int64_t left = at - clip_song();
        int32_t pace = film.pace;
        pthread_mutex_unlock(&film.lock);
        if (left < -CLIP_LATE_MS) return 0;
        if (left <= 4) return 1;
        left = pace > 0 ? left * 100 / pace : 30;
        film_sleep(left < 30 ? left : 30);
    }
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
static bool film_begin(const uint8_t *path, size_t len, bool clip) {
    char *name = malloc(len + 1);
    if (!name) return false;
    memcpy(name, path, len);
    name[len] = 0;
    pthread_mutex_lock(&film.lock);
    if (++film.last == 0) film.last = 1;
    uint32_t id = film.id = film.last;
    film.fresh = film.lost = false;
    film.clip = clip;
    film.pieces = 0;
    film.looked = film.due = film_now();
    pthread_mutex_unlock(&film.lock);
    bool ok = strlen(name) == len && film_start(id, name);
    free(name);
    if (!ok) bc_audio_film_close();
    return ok;
}
// Starts a film over and over again, in place of the one before.
bool bc_audio_film_open(const uint8_t *path, size_t len) { return film_begin(path, len, false); }
// Starts a music video of that size, whose pieces are still to come. `clip_clock` is to be told first where the song is.
bool bc_audio_clip_open(uint32_t wide, uint32_t high) {
    if (wide < 16 || high < 16 || wide > FILM_SIDE || high > FILM_SIDE) return false;
    pthread_mutex_lock(&film.lock);
    film.want_wide = wide;
    film.want_high = high;
    pthread_mutex_unlock(&film.lock);
    return film_begin((const uint8_t *)"", 0, true);
}
void bc_audio_clip_clock(int64_t song, int32_t pace) {
    pthread_mutex_lock(&film.lock);
    film.song = song;
    film.since = film_now();
    film.pace = pace;
    pthread_mutex_unlock(&film.lock);
}
// The next piece, a file of its own, which goes from one millisecond of the song to another. False when there is no room yet.
bool bc_audio_clip_feed(const uint8_t *path, size_t len, int64_t from, int64_t to) {
    if (len == 0 || len >= CLIP_PATH) return false;
    pthread_mutex_lock(&film.lock);
    bool ok = film.id && film.clip && film.pieces < CLIP_PIECES;
    if (ok) {
        uint32_t at = film.pieces++;
        memcpy(film.piece[at].path, path, len);
        film.piece[at].path[len] = 0;
        film.piece[at].from = from;
        film.piece[at].to = to;
    }
    pthread_mutex_unlock(&film.lock);
    return ok;
}
// The width of a picture that wasn't taken yet and, 65536 times that, its height, 0 when there is none, or -1 when there won't be. `wait` is in how many
// milliseconds to ask again.
int32_t bc_audio_film_look(int64_t *wait) {
    pthread_mutex_lock(&film.lock);
    int64_t now = film_now(), left = film.due - now;
    film.looked = now;
    int32_t side = !film.id || film.lost ? -1 : film.fresh ? (int32_t)(film.high << 16 | film.wide) : 0;
    // One that is late is asked for often, but not for as long as it takes to start.
    *wait = left > 100 ? 100 : left > 1 ? left + 1 : left > -100 ? 4 : 30;
    pthread_mutex_unlock(&film.lock);
    return side;
}
bool bc_audio_film_take(uint8_t *out, size_t len) {
    pthread_mutex_lock(&film.lock);
    bool ok = film.id && film.fresh && film.front && len == (size_t)film.wide * film.high * 4;
    if (ok) memcpy(out, film.front, len);
    film.fresh = false;
    pthread_mutex_unlock(&film.lock);
    return ok;
}
