// The film of a verse, for `reel.blood`: a still picture with lines of letters over it that light up as they are sung, written
// as an MP4 with H.264 and AAC on a thread of its own. The encoders do what such a film needs and no more: only the squares
// that change are sent again, and nothing in the picture moves. Part of ink.c, whose letters it uses.
#include "codes.h"
#if defined(_WIN32)
#include <windows.h>
// Words that Windows' headers keep for themselves.
#undef near
#undef far
#else
#include <pthread.h>
#endif
#include <stdatomic.h>

enum { REEL_FPS = 30, REEL_GOP = 90, REEL_QP = 21, REEL_RATE = 48000, REEL_FADE_MS = 450 };

typedef struct { uint8_t *b; size_t n, cap; uint64_t acc; int left; bool bad; } Bits;

static void bits_byte(Bits *b, uint8_t v) {
    if (b->n == b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 4096;
        uint8_t *p = realloc(b->b, cap);
        if (!p) { b->bad = true; return; }
        b->b = p;
        b->cap = cap;
    }
    b->b[b->n++] = v;
}
static void bits_put(Bits *b, uint32_t v, int n) {
    b->acc = b->acc << n | (n < 32 ? v & ((1u << n) - 1) : v);
    b->left += n;
    while (b->left >= 8) { b->left -= 8; bits_byte(b, (uint8_t)(b->acc >> b->left)); }
}
static void bits_ue(Bits *b, uint32_t v) { int n = 0; while ((v + 1) >> (n + 1)) n++; bits_put(b, 0, n); bits_put(b, v + 1, n + 1); }
static void bits_se(Bits *b, int v) { bits_ue(b, v > 0 ? (uint32_t)(2 * v - 1) : (uint32_t)(-2 * v)); }
static void bits_raw(Bits *b, const void *p, size_t n) { for (size_t i = 0; i < n; i++) bits_byte(b, ((const uint8_t *)p)[i]); }

// The film.

typedef struct { int64_t from, to; } ReelLine;
// Letters, or a dot, as how much of each point they cover. `sings` when it is lit from left to right between two moments.
typedef struct { uint8_t *mask; int x, y, w, h, line; float alpha; int64_t from, to; bool sings; } ReelPiece;
typedef struct { uint32_t *size, *at; uint32_t n, cap; } ReelList;

typedef struct {
    int w, h, mw, mh;             // the picture, and in squares of 16
    uint8_t *base, *src, *rec;    // as it is without letters, as it should be now, and as a player has it: Y, then U, then V
    uint8_t *was;                 // `src` of the frame before
    uint8_t *rgba;                // the picture itself, for `look`
    uint8_t *nnz;                 // how many numbers each block of 4 by 4 took: 24 to a square
    ReelLine *lines;
    ReelPiece *pieces;
    uint32_t n_lines, n_pieces;
    float *pcm;                   // both channels in turn
    uint64_t samples;
    char *path;
    int64_t ms;
    atomic_int done, stop;        // in hundredths; 101 when it is ready and -1 when it is not to be
#if defined(_WIN32)
    HANDLE thread;
#else
    pthread_t thread;
#endif
    bool runs;
} Reel;
static Reel *reel;

static float reel_ease(float x) { x = x < 0 ? 0 : x > 1 ? 1 : x; return x * x * x * (x * (x * 6 - 15) + 10); }
static float reel_falloff(float away) {
    static const float F[5] = {1.0f, 0.70f, 0.52f, 0.40f, 0.32f};
    if (away >= 4) return F[4];
    int i = (int)away;
    return F[i] + (F[i + 1] - F[i]) * (away - (float)i);
}
// How bright a line is, unlit and lit, `t` milliseconds in. Before 0 all of it is lit.
static void reel_line(const Reel *r, int line, int64_t t, float *dim, float *lit) {
    if (t < 0) { *dim = *lit = 1; return; }
    float at = 0;
    for (uint32_t i = 1; i < r->n_lines; i++) at += reel_ease((float)(t - r->lines[i].from) / REEL_FADE_MS);
    const ReelLine *l = &r->lines[line];
    *dim = 0.45f * reel_falloff(fabsf((float)line - at));
    float in = l->from <= 0 ? 1 : reel_ease((float)(t - l->from) / REEL_FADE_MS), out = (uint32_t)line + 1 == r->n_lines ? 0 : reel_ease((float)(t - l->to) / REEL_FADE_MS);
    *lit = in * (1 - out);
}
// How bright each column of a piece is.
static void reel_columns(const Reel *r, const ReelPiece *p, int64_t t, float *out) {
    float dim, lit;
    reel_line(r, p->line, t, &dim, &lit);
    const float feather = (float)p->h * 0.7f;
    const float edge = p->to > p->from ? (float)(t - p->from) / (float)(p->to - p->from) : t >= p->from;
    const float reach = (edge < 0 ? 0 : edge > 1 ? 1 : edge) * ((float)p->w + feather);
    for (int x = 0; x < p->w; x++) {
        float k = !p->sings || t < 0 ? 1 : (reach - (float)x) / feather;
        k = k < 0 ? 0 : k > 1 ? 1 : k;
        out[x] = p->alpha * (dim + (1 - dim) * lit * k);
    }
}
static void reel_yuv(const uint8_t *rgba, int w, int h, int pw, int ph, uint8_t *out) {
    uint8_t *u = out + pw * ph, *v = u + pw * ph / 4;
    for (int y = 0; y < ph; y++) for (int x = 0; x < pw; x++) {
        const uint8_t *p = rgba + 4 * ((size_t)(y < h ? y : h - 1) * (size_t)w + (size_t)(x < w ? x : w - 1));
        out[y * pw + x] = (uint8_t)(16.5f + 0.18259f * p[0] + 0.61423f * p[1] + 0.06201f * p[2]);
    }
    for (int y = 0; y < ph / 2; y++) for (int x = 0; x < pw / 2; x++) {
        float c[3] = {0};
        for (int i = 0; i < 4; i++) {
            int yy = 2 * y + (i >> 1), xx = 2 * x + (i & 1);
            const uint8_t *p = rgba + 4 * ((size_t)(yy < h ? yy : h - 1) * (size_t)w + (size_t)(xx < w ? xx : w - 1));
            for (int k = 0; k < 3; k++) c[k] += p[k] * 0.25f;
        }
        u[y * pw / 2 + x] = (uint8_t)(128.5f - 0.10064f * c[0] - 0.33857f * c[1] + 0.43922f * c[2]);
        v[y * pw / 2 + x] = (uint8_t)(128.5f + 0.43922f * c[0] - 0.39894f * c[1] - 0.04027f * c[2]);
    }
}
// Puts the letters of moment `t` on `src`. White is 235, 128 and 128.
static void reel_paint(Reel *r, int64_t t, float *row) {
    const int pw = r->mw * 16, ph = r->mh * 16;
    memcpy(r->src, r->base, (size_t)(pw * ph * 3 / 2));
    for (uint32_t i = 0; i < r->n_pieces; i++) {
        const ReelPiece *p = &r->pieces[i];
        reel_columns(r, p, t, row);
        for (int y = 0; y < p->h; y++) for (int x = 0; x < p->w; x++) {
            uint8_t m = p->mask[y * p->w + x];
            if (!m) continue;
            uint8_t *d = &r->src[(p->y + y) * pw + p->x + x];
            *d = (uint8_t)((float)*d + (235.0f - (float)*d) * row[x] * (float)m / 255.0f + 0.5f);
        }
        for (int y = p->y & ~1; y < p->y + p->h; y += 2) for (int x = p->x & ~1; x < p->x + p->w; x += 2) {
            float a = 0;
            for (int k = 0; k < 4; k++) {
                int yy = y + (k >> 1) - p->y, xx = x + (k & 1) - p->x;
                if (yy >= 0 && xx >= 0 && yy < p->h && xx < p->w) a += row[xx] * (float)p->mask[yy * p->w + xx] / 1020.0f;
            }
            if (a <= 0) continue;
            for (int k = 0; k < 2; k++) {
                uint8_t *d = &r->src[pw * ph * (4 + k) / 4 + y / 2 * pw / 2 + x / 2];
                *d = (uint8_t)((float)*d + (128.0f - (float)*d) * a + 0.5f);
            }
        }
    }
}

// H.264: Constrained Baseline, one slice, no deblocking, whole squares only.

static const uint8_t H264_ZIGZAG[16] = {0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15};
// Where the 16 blocks of a square are, in the order they are sent.
static const uint8_t H264_BX[16] = {0, 1, 0, 1, 2, 3, 2, 3, 0, 1, 0, 1, 2, 3, 2, 3}, H264_BY[16] = {0, 0, 1, 1, 0, 0, 1, 1, 2, 2, 3, 3, 2, 2, 3, 3};
static const int H264_MF[6][3] = {{13107, 5243, 8066}, {11916, 4660, 7490}, {10082, 4194, 6554}, {9362, 3647, 5825}, {8192, 3355, 5243}, {7282, 2893, 4559}};
static const int H264_V[6][3] = {{10, 16, 13}, {11, 18, 14}, {13, 20, 16}, {14, 23, 18}, {16, 25, 20}, {18, 29, 23}};
static int h264_kind(int i) { int x = i & 3, y = i >> 2; return (x & 1) && (y & 1) ? 1 : (x & 1) || (y & 1) ? 2 : 0; }

static void h264_forward(int *b) {
    for (int k = 0; k < 2; k++) for (int i = 0; i < 4; i++) {
        int *p = k ? b + i : b + 4 * i, s = k ? 4 : 1;
        int a = p[0] + p[3 * s], c = p[s] + p[2 * s], d = p[s] - p[2 * s], e = p[0] - p[3 * s];
        p[0] = a + c; p[s] = 2 * e + d; p[2 * s] = a - c; p[3 * s] = e - 2 * d;
    }
}
static void h264_inverse(int *b, uint8_t *dst, int stride) {
    for (int k = 0; k < 2; k++) for (int i = 0; i < 4; i++) {
        int *p = k ? b + i : b + 4 * i, s = k ? 4 : 1;
        int a = p[0] + p[2 * s], c = p[0] - p[2 * s], d = (p[s] >> 1) - p[3 * s], e = p[s] + (p[3 * s] >> 1);
        p[0] = a + e; p[3 * s] = a - e; p[s] = c + d; p[2 * s] = c - d;
    }
    for (int i = 0; i < 16; i++) {
        uint8_t *q = &dst[(i >> 2) * stride + (i & 3)];
        int v = *q + ((b[i] + 32) >> 6);
        *q = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
    }
}
static int h264_quant(int c, int mf, int shift, bool intra) {
    int f = (1 << shift) / (intra ? 3 : 6), a = c < 0 ? -c : c;
    int q = (int)(((int64_t)a * mf + f) >> shift);
    return c < 0 ? -q : q;
}

// 9.2: `n` numbers in the order they are sent. `near` is how many those beside it took, or -1 for the 2 by 2 of a colour.
static int h264_residual(Bits *b, const int *c, int n, int near) {
    int level[16], run[16], total = 0, zeros = 0, ones = 0, last = -1;
    for (int i = 0; i < n; i++) if (c[i]) { level[total] = c[i]; run[total] = i - last - 1; zeros += run[total++]; last = i; }
    while (ones < 3 && ones < total && (level[total - 1 - ones] == 1 || level[total - 1 - ones] == -1)) ones++;
    int k = total * 4 + ones;
    if (near < 0) bits_put(b, H264_CHROMA_DC_COEFF_TOKEN_BITS[k], H264_CHROMA_DC_COEFF_TOKEN_LEN[k]);
    else { int t = near < 2 ? 0 : near < 4 ? 1 : near < 8 ? 2 : 3; bits_put(b, H264_COEFF_TOKEN_BITS[t][k], H264_COEFF_TOKEN_LEN[t][k]); }
    if (!total) return 0;
    int suffix = total > 10 && ones < 3 ? 1 : 0;
    for (int i = 0; i < total; i++) {
        int v = level[total - 1 - i];
        if (i < ones) { bits_put(b, v < 0, 1); continue; }
        int code = v > 0 ? 2 * v - 2 : -2 * v - 1;
        if (i == ones && ones < 3) code -= 2;
        if (suffix == 0 && code < 14) bits_put(b, 1, code + 1);
        else if (suffix == 0 && code < 30) { bits_put(b, 1, 15); bits_put(b, (uint32_t)(code - 14), 4); }
        else if (suffix > 0 && code < 15 << suffix) { bits_put(b, 1, (code >> suffix) + 1); bits_put(b, (uint32_t)code, suffix); }
        else {
            code -= suffix == 0 ? 30 : 15 << suffix;
            int prefix = 15;
            while (code >= 1 << (prefix - 3)) { code -= 1 << (prefix - 3); prefix++; }
            bits_put(b, 1, prefix + 1);
            bits_put(b, (uint32_t)code, prefix - 3);
        }
        if (suffix == 0) suffix = 1;
        if ((v < 0 ? -v : v) > 3 << (suffix - 1) && suffix < 6) suffix++;
    }
    if (total < n) {
        if (near < 0) bits_put(b, H264_CHROMA_DC_TOTAL_ZEROS_BITS[total - 1][zeros], H264_CHROMA_DC_TOTAL_ZEROS_LEN[total - 1][zeros]);
        else bits_put(b, H264_TOTAL_ZEROS_BITS[total - 1][zeros], H264_TOTAL_ZEROS_LEN[total - 1][zeros]);
    }
    for (int i = total - 1; i > 0 && zeros > 0; i--) {
        int t = (zeros > 7 ? 7 : zeros) - 1;
        bits_put(b, H264_RUN_BITS[t][run[i]], H264_RUN_LEN[t][run[i]]);
        zeros -= run[i];
    }
    return total;
}
// How many numbers the blocks to the left and above took: `at` 0 for brightness, 16 and 20 for the colours, `n` blocks a side.
static int h264_near(const Reel *r, int mx, int my, int at, int n, int bx, int by) {
    const uint8_t *me = &r->nnz[24 * (my * r->mw + mx)];
    int a = bx ? me[at + by * n + bx - 1] : mx ? me[-24 + at + by * n + n - 1] : -1;
    int b = by ? me[at + (by - 1) * n + bx] : my ? me[-24 * r->mw + at + (n - 1) * n + bx] : -1;
    return a < 0 ? (b < 0 ? 0 : b) : b < 0 ? a : (a + b + 1) >> 1;
}

// Guesses a square of `n` from what is beside it: 0 from above, 1 from the left, 2 their mean, 3 a slope. False where it cannot.
static bool h264_guess(const uint8_t *q, int stride, int n, int mode, bool left, bool top, uint8_t *out) {
    const uint8_t *up = q - stride;
    if ((mode == 0 && !top) || (mode == 1 && !left) || (mode == 3 && !(left && top))) return false;
    if (mode == 0) for (int y = 0; y < n; y++) memcpy(out + y * n, up, (size_t)n);
    else if (mode == 1) for (int y = 0; y < n; y++) memset(out + y * n, q[y * stride - 1], (size_t)n);
    else if (mode == 3) {
        const int half = n / 2;
        int H = 0, V = 0;
        for (int i = 1; i <= half; i++) { H += i * (up[half - 1 + i] - up[half - 1 - i]); V += i * (q[(half - 1 + i) * stride - 1] - q[(half - 1 - i) * stride - 1]); }
        const int b = n == 16 ? (5 * H + 32) >> 6 : (34 * H + 32) >> 6, c = n == 16 ? (5 * V + 32) >> 6 : (34 * V + 32) >> 6, a = 16 * (q[(n - 1) * stride - 1] + up[n - 1]);
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) { int v = (a + b * (x - half + 1) + c * (y - half + 1) + 16) >> 5; out[y * n + x] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }
    } else if (n == 16) {
        int s = 0;
        for (int i = 0; i < 16; i++) s += (left ? q[i * stride - 1] : 0) + (top ? up[i] : 0);
        memset(out, left && top ? (s + 16) >> 5 : left || top ? (s + 8) >> 4 : 128, 256);
    } else for (int k = 0; k < 4; k++) {
        // A colour's mean is by quarters, and those off the diagonal look one way first.
        const int bx = k & 1, by = k >> 1;
        int l = 0, u = 0;
        for (int i = 0; i < 4; i++) { l += left ? q[(by * 4 + i) * stride - 1] : 0; u += top ? up[bx * 4 + i] : 0; }
        int v = bx == by ? (left && top ? (l + u + 4) >> 3 : left ? (l + 2) >> 2 : top ? (u + 2) >> 2 : 128)
              : bx ? (top ? (u + 2) >> 2 : left ? (l + 2) >> 2 : 128) : (left ? (l + 2) >> 2 : top ? (u + 2) >> 2 : 128);
        for (int y = 0; y < 4; y++) memset(out + (by * 4 + y) * 8 + bx * 4, v, 4);
    }
    return true;
}
static int h264_far(const uint8_t *a, int stride, const uint8_t *g, int n) {
    int s = 0;
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) { int d = a[y * stride + x] - g[y * n + x]; s += d < 0 ? -d : d; }
    return s;
}

// One square. `skip` counts those left as they were since the last one sent.
static void h264_square(Reel *r, Bits *b, int mx, int my, bool intra, uint32_t *skip) {
    const int pw = r->mw * 16, ph = r->mh * 16, cw = pw / 2, per = REEL_QP / 6, m = REEL_QP % 6;
    uint8_t *me = &r->nnz[24 * (my * r->mw + mx)];
    memset(me, 0, 24);
    uint8_t *y0 = &r->rec[my * 16 * pw + mx * 16];
    const uint8_t *s0 = &r->src[my * 16 * pw + mx * 16];
    uint8_t *c0[2];
    const uint8_t *t0[2];
    for (int k = 0; k < 2; k++) { size_t at = (size_t)(pw * ph * (4 + k) / 4 + my * 8 * cw + mx * 8); c0[k] = r->rec + at; t0[k] = r->src + at; }
    int mode = 0, tint = 0;
    if (intra) {
        uint8_t g[256], best[256];
        int least = INT32_MAX;
        for (int k = 0; k < 4; k++) {
            if (!h264_guess(y0, pw, 16, k, mx > 0, my > 0, g)) continue;
            int far = h264_far(s0, pw, g, 16);
            if (far < least) { least = far; mode = k; memcpy(best, g, 256); }
        }
        // A colour's guesses are the same four under other numbers: mean, left, above, slope.
        static const int AS[4] = {2, 1, 0, 3};
        uint8_t two[2][64], keep[2][64];
        least = INT32_MAX;
        for (int k = 0; k < 4; k++) {
            if (!h264_guess(c0[0], cw, 8, AS[k], mx > 0, my > 0, two[0]) || !h264_guess(c0[1], cw, 8, AS[k], mx > 0, my > 0, two[1])) continue;
            int far = h264_far(t0[0], cw, two[0], 8) + h264_far(t0[1], cw, two[1], 8);
            if (far < least) { least = far; tint = k; memcpy(keep, two, sizeof keep); }
        }
        for (int y = 0; y < 16; y++) memcpy(y0 + y * pw, best + y * 16, 16);
        for (int k = 0; k < 2; k++) for (int y = 0; y < 8; y++) memcpy(c0[k] + y * cw, keep[k] + y * 8, 8);
    }
    // `rec` holds the guess by now; what is sent is what it lacks.
    int luma[16][16], dc[16] = {0}, chroma[2][4][16], cdc[2][4], cbp = 0;
    for (int i = 0; i < 16; i++) {
        int c[16];
        const int at = H264_BY[i] * 4 * pw + H264_BX[i] * 4;
        for (int k = 0; k < 16; k++) c[k] = s0[at + (k >> 2) * pw + (k & 3)] - y0[at + (k >> 2) * pw + (k & 3)];
        h264_forward(c);
        if (intra) dc[H264_BY[i] * 4 + H264_BX[i]] = c[0];
        for (int k = 0; k < 16; k++) luma[i][k] = k == 0 && intra ? 0 : h264_quant(c[k], H264_MF[m][h264_kind(k)], 15 + per, intra);
        for (int k = 0; k < 16; k++) if (luma[i][k]) cbp |= intra ? 15 : 1 << (i >> 2);
    }
    if (intra) {
        for (int k = 0; k < 2; k++) for (int i = 0; i < 4; i++) {
            int *p = k ? dc + i : dc + 4 * i, s = k ? 4 : 1;
            int a = p[0] + p[3 * s], c = p[s] + p[2 * s], d = p[s] - p[2 * s], e = p[0] - p[3 * s];
            p[0] = a + c; p[s] = e + d; p[2 * s] = a - c; p[3 * s] = e - d;
        }
        for (int i = 0; i < 16; i++) dc[i] = h264_quant(dc[i] / 2, H264_MF[m][0], 16 + per, true);
    }
    int warm = 0;
    for (int k = 0; k < 2; k++) {
        for (int i = 0; i < 4; i++) {
            int c[16];
            const int at = (i >> 1) * 4 * cw + (i & 1) * 4;
            for (int j = 0; j < 16; j++) c[j] = t0[k][at + (j >> 2) * cw + (j & 3)] - c0[k][at + (j >> 2) * cw + (j & 3)];
            h264_forward(c);
            cdc[k][i] = c[0];
            chroma[k][i][0] = 0;
            for (int j = 1; j < 16; j++) if ((chroma[k][i][j] = h264_quant(c[j], H264_MF[m][h264_kind(j)], 15 + per, intra))) warm = 2;
        }
        int *d = cdc[k], a = d[0] + d[1], c = d[2] + d[3], e = d[0] - d[1], f = d[2] - d[3];
        d[0] = a + c; d[1] = e + f; d[2] = a - c; d[3] = e - f;
        for (int i = 0; i < 4; i++) if ((d[i] = h264_quant(d[i], H264_MF[m][0], 16 + per, intra)) && !warm) warm = 1;
    }
    cbp |= warm << 4;
    if (!intra && !cbp) { (*skip)++; return; }
    if (intra) {
        bits_ue(b, (uint32_t)(1 + mode + 4 * warm + ((cbp & 15) ? 12 : 0)));
        bits_ue(b, (uint32_t)tint);
        bits_se(b, 0);
    } else {
        bits_ue(b, *skip);
        *skip = 0;
        bits_ue(b, 0);
        bits_se(b, 0);
        bits_se(b, 0);
        uint32_t code = 0;
        while (H264_CBP_INTER[code] != cbp) code++;
        bits_ue(b, code);
        bits_se(b, 0);
    }
    int z[16];
    if (intra) { for (int i = 0; i < 16; i++) z[i] = dc[H264_ZIGZAG[i]]; h264_residual(b, z, 16, h264_near(r, mx, my, 0, 4, 0, 0)); }
    for (int i = 0; i < 16; i++) if (cbp >> (i >> 2) & 1) {
        const int near = h264_near(r, mx, my, 0, 4, H264_BX[i], H264_BY[i]);
        for (int k = 0; k < 16; k++) z[k] = luma[i][H264_ZIGZAG[k]];
        me[H264_BY[i] * 4 + H264_BX[i]] = (uint8_t)(intra ? h264_residual(b, z + 1, 15, near) : h264_residual(b, z, 16, near));
    }
    if (warm) for (int k = 0; k < 2; k++) h264_residual(b, cdc[k], 4, -1);
    if (warm == 2) for (int k = 0; k < 2; k++) for (int i = 0; i < 4; i++) {
        const int near = h264_near(r, mx, my, 16 + 4 * k, 2, i & 1, i >> 1);
        for (int j = 0; j < 16; j++) z[j] = chroma[k][i][H264_ZIGZAG[j]];
        me[16 + 4 * k + i] = (uint8_t)h264_residual(b, z + 1, 15, near);
    }
    // And now what a player makes of it.
    if (intra) {
        for (int k = 0; k < 2; k++) for (int i = 0; i < 4; i++) {
            int *p = k ? dc + i : dc + 4 * i, s = k ? 4 : 1;
            int a = p[0] + p[3 * s], c = p[s] + p[2 * s], d = p[s] - p[2 * s], e = p[0] - p[3 * s];
            p[0] = a + c; p[s] = e + d; p[2 * s] = a - c; p[3 * s] = e - d;
        }
        const int scale = H264_V[m][0] * 16;
        for (int i = 0; i < 16; i++) dc[i] = (dc[i] * scale + (1 << (5 - per))) >> (6 - per);
    }
    for (int i = 0; i < 16; i++) {
        int c[16];
        for (int k = 0; k < 16; k++) c[k] = luma[i][k] * H264_V[m][h264_kind(k)] * (1 << per);
        if (intra) c[0] = dc[H264_BY[i] * 4 + H264_BX[i]];
        h264_inverse(c, &y0[H264_BY[i] * 4 * pw + H264_BX[i] * 4], pw);
    }
    for (int k = 0; k < 2; k++) {
        int *d = cdc[k], a = d[0] + d[1], e = d[0] - d[1], g = d[2] + d[3], f = d[2] - d[3];
        const int f4[4] = {a + g, e + f, a - g, e - f};
        for (int i = 0; i < 4; i++) {
            int c[16];
            for (int j = 0; j < 16; j++) c[j] = chroma[k][i][j] * H264_V[m][h264_kind(j)] * (1 << per);
            c[0] = (f4[i] * H264_V[m][0] * 16 * (1 << per)) >> 5;
            h264_inverse(c, &c0[k][(i >> 1) * 4 * cw + (i & 1) * 4], cw);
        }
    }
}
static bool reel_same(const Reel *r, int mx, int my) {
    const int pw = r->mw * 16, ph = r->mh * 16;
    for (int y = 0; y < 16; y++) { size_t at = (size_t)((my * 16 + y) * pw + mx * 16); if (memcmp(r->src + at, r->was + at, 16) != 0) return false; }
    for (int k = 4; k < 6; k++) for (int y = 0; y < 8; y++) { size_t at = (size_t)(pw * ph * k / 4 + (my * 8 + y) * pw / 2 + mx * 8); if (memcmp(r->src + at, r->was + at, 8) != 0) return false; }
    return true;
}
static void h264_end(Bits *b) { bits_put(b, 1, 1); if (b->left) bits_put(b, 0, 8 - b->left); }
// A part with its length in front, and a 3 wherever it would otherwise look like the start of another.
static void h264_wrap(Bits *out, const Bits *in, uint8_t head, int len) {
    const size_t at = out->n;
    for (int i = 0; i < len; i++) bits_byte(out, 0);
    bits_byte(out, head);
    int zeros = 0;
    for (size_t i = 0; i < in->n; i++) {
        if (zeros == 2 && in->b[i] <= 3) { bits_byte(out, 3); zeros = 0; }
        bits_byte(out, in->b[i]);
        zeros = in->b[i] ? 0 : zeros + 1;
    }
    const size_t n = out->n - at - (size_t)len;
    if (!out->bad) for (int i = 0; i < len; i++) out->b[at + (size_t)i] = (uint8_t)(n >> 8 * (len - 1 - i));
}
static void h264_frame(Reel *r, Bits *b, Bits *out, uint32_t n) {
    const uint32_t in = n % REEL_GOP;
    const bool intra = in == 0;
    b->n = 0;
    bits_ue(b, 0);
    bits_ue(b, intra ? 7 : 5);
    bits_ue(b, 0);
    bits_put(b, in, 8);
    if (intra) { bits_ue(b, n / REEL_GOP & 1); bits_put(b, 0, 2); } else bits_put(b, 0, 3);
    bits_se(b, 0);
    bits_ue(b, 1);
    uint32_t skip = 0;
    for (int my = 0; my < r->mh; my++) for (int mx = 0; mx < r->mw; mx++) {
        if (!intra && reel_same(r, mx, my)) { memset(&r->nnz[24 * (my * r->mw + mx)], 0, 24); skip++; continue; }
        h264_square(r, b, mx, my, intra, &skip);
    }
    if (skip) bits_ue(b, skip);
    h264_end(b);
    h264_wrap(out, b, intra ? 0x65 : 0x61, 4);
}
static void h264_heads(const Reel *r, Bits *b, Bits *sps, Bits *pps) {
    b->n = 0;
    bits_put(b, 0x42C028, 24);
    bits_ue(b, 0);
    bits_ue(b, 4);
    bits_ue(b, 2);
    bits_ue(b, 1);
    bits_put(b, 0, 1);
    bits_ue(b, (uint32_t)r->mw - 1);
    bits_ue(b, (uint32_t)r->mh - 1);
    bits_put(b, 3, 2);
    bits_put(b, 1, 1);
    bits_ue(b, 0); bits_ue(b, (uint32_t)(r->mw * 16 - r->w) / 2); bits_ue(b, 0); bits_ue(b, (uint32_t)(r->mh * 16 - r->h) / 2);
    // Square points, and the colours of BT.709 in the usual range.
    bits_put(b, 1, 1); bits_put(b, 0, 2); bits_put(b, 1, 1); bits_put(b, 5, 3); bits_put(b, 0, 1); bits_put(b, 1, 1);
    bits_put(b, 1, 8); bits_put(b, 1, 8); bits_put(b, 1, 8);
    bits_put(b, 0, 5); bits_put(b, 0, 1);
    h264_end(b);
    h264_wrap(sps, b, 0x67, 2);
    b->n = 0;
    bits_ue(b, 0); bits_ue(b, 0); bits_put(b, 0, 2); bits_ue(b, 0); bits_ue(b, 0); bits_ue(b, 0); bits_put(b, 0, 3);
    bits_se(b, REEL_QP - 26); bits_se(b, 0); bits_se(b, 0);
    bits_put(b, 4, 3);
    h264_end(b);
    h264_wrap(pps, b, 0x68, 2);
}

// AAC-LC: long blocks only, and as fine as each band needs so that its neighbours cover what it loses.

enum { AAC_BANDS = 45 };
static const uint16_t AAC_EDGE[AAC_BANDS + 1] = {0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 48, 56, 64, 72, 80, 88, 96, 108, 120, 132, 144, 160,
    176, 196, 216, 240, 264, 292, 320, 352, 384, 416, 448, 480, 512, 544, 576, 608, 640, 672, 704, 736, 768, 800, 832};
static const uint32_t *const AAC_BOOKS[12] = {NULL, AAC_BOOK1, AAC_BOOK2, AAC_BOOK3, AAC_BOOK4, AAC_BOOK5, AAC_BOOK6, AAC_BOOK7, AAC_BOOK8, AAC_BOOK9, AAC_BOOK10, AAC_BOOK11};
static const uint8_t AAC_TOP[12] = {0, 1, 1, 2, 2, 4, 4, 7, 7, 12, 12, 255};

typedef struct { float window[2048], cosine[512], sine[512], fc[256], fs[256]; } Aac;
static void aac_init(Aac *a) {
    const double pi = 3.14159265358979323846;
    for (int i = 0; i < 2048; i++) a->window[i] = (float)sin(pi / 2048 * (i + 0.5));
    for (int i = 0; i < 512; i++) { double t = 2 * pi / 2048 * (i + 0.125); a->cosine[i] = (float)cos(t); a->sine[i] = (float)sin(t); }
    for (int i = 0; i < 256; i++) { a->fc[i] = (float)cos(2 * pi * i / 512); a->fs[i] = (float)-sin(2 * pi * i / 512); }
}
static void aac_fft(const Aac *a, float *re, float *im) {
    for (int i = 1, j = 0; i < 512; i++) {
        int bit = 256;
        for (; j & bit; bit >>= 1) j ^= bit;
        j |= bit;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int n = 2; n <= 512; n *= 2) for (int i = 0; i < 512; i += n) for (int k = 0; k < n / 2; k++) {
        const float c = a->fc[k * (512 / n)], s = a->fs[k * (512 / n)];
        float *r0 = &re[i + k], *i0 = &im[i + k], *r1 = &re[i + k + n / 2], *i1 = &im[i + k + n / 2];
        const float tr = *r1 * c - *i1 * s, ti = *r1 * s + *i1 * c;
        *r1 = *r0 - tr; *i1 = *i0 - ti; *r0 += tr; *i0 += ti;
    }
}
// 2048 samples to 1024 pitches, folded to a quarter of the length first.
static void aac_mdct(const Aac *a, const float *in, float *out) {
    float x[1024], re[512], im[512];
    #define W(i) (in[i] * a->window[i])
    for (int i = 0; i < 512; i++) { x[i] = -W(1535 - i) - W(1536 + i); x[512 + i] = W(i) - W(1023 - i); }
    #undef W
    for (int i = 0; i < 512; i++) {
        const float p = x[2 * i], q = x[1023 - 2 * i], c = a->cosine[i], s = a->sine[i];
        re[i] = p * c + q * s; im[i] = q * c - p * s;
    }
    aac_fft(a, re, im);
    for (int i = 0; i < 512; i++) {
        const float c = a->cosine[i], s = a->sine[i];
        out[2 * i] = 2 * (re[i] * c + im[i] * s);
        out[1023 - 2 * i] = 2 * (re[i] * s - im[i] * c);
    }
}
static int aac_code(int book, const int *q, Bits *b) {
    int n = 0;
    const int step = book <= 4 ? 4 : 2, mod = book <= 2 ? 3 : book <= 4 ? 3 : book <= 6 ? 9 : book <= 8 ? 8 : book <= 10 ? 13 : 17;
    const bool sign = book <= 2 || book == 5 || book == 6;
    int k = 0;
    for (int i = 0; i < step; i++) { int v = q[i], m = v < 0 ? -v : v; k = k * mod + (sign ? v + mod / 2 : m > 16 ? 16 : m); }
    const uint32_t e = AAC_BOOKS[book][k];
    n = (int)(e & 31);
    if (b) bits_put(b, e >> 5, n);
    if (!sign) for (int i = 0; i < step; i++) if (q[i]) { n++; if (b) bits_put(b, q[i] < 0, 1); }
    if (book == 11) for (int i = 0; i < 2; i++) {
        int m = q[i] < 0 ? -q[i] : q[i];
        if (m < 16) continue;
        int top = 4;
        while (m >> (top + 1)) top++;
        n += 2 * top - 3;
        if (b) { bits_put(b, (1u << (top - 3)) - 2, top - 3); bits_put(b, (uint32_t)m - (1u << top), top); }
    }
    return n;
}
static float aac_try(const float *x, int n, int sf, int *q) {
    const float down = powf(2, -0.1875f * (float)(sf - 100)), up = powf(2, 0.25f * (float)(sf - 100));
    float lost = 0;
    for (int i = 0; i < n; i++) {
        const float m = fabsf(x[i]);
        float v = sqrtf(m * sqrtf(m)) * down + 0.4054f;
        if (v > 8191) v = 8191;
        const int k = (int)v;
        q[i] = x[i] < 0 ? -k : k;
        const float d = m - (k < 2 ? (float)k : (float)k * cbrtf((float)k)) * up;
        lost += d * d;
    }
    return lost;
}
// `loose` is how much more than usual may be lost.
static void aac_channel(Bits *b, const float *x, float loose) {
    float power[AAC_BANDS], room[AAC_BANDS];
    int q[1024], sf[AAC_BANDS], book[AAC_BANDS], last = 0;
    for (int i = 0; i < AAC_BANDS; i++) { power[i] = 0; for (int k = AAC_EDGE[i]; k < AAC_EDGE[i + 1]; k++) power[i] += x[k] * x[k]; }
    // What a band covers falls off quickly towards the low and slowly towards the high.
    for (int i = 0; i < AAC_BANDS; i++) { float up = i ? room[i - 1] * 0.10f : 0; room[i] = power[i] > up ? power[i] : up; }
    for (int i = AAC_BANDS - 2; i >= 0; i--) { float down = room[i + 1] * 0.01f; if (down > room[i]) room[i] = down; }
    for (int i = 0; i < AAC_BANDS; i++) {
        const int at = AAC_EDGE[i], n = AAC_EDGE[i + 1] - at;
        const float allowed = room[i] * (i < 30 ? 0.003f : 0.008f) * loose + 40.0f * (float)n;
        book[i] = 0;
        sf[i] = -1;
        if (power[i] <= allowed) { for (int k = at; k < at + n; k++) q[k] = 0; continue; }
        // As if every point lost a twelfth of a step squared, and then a little finer until it fits.
        float peak = 0;
        for (int k = at; k < at + n; k++) if (fabsf(x[k]) > peak) peak = fabsf(x[k]);
        int s = 100 + (int)(4 * log2f(sqrtf(12 * allowed / (float)n)) - log2f(powf(peak, 0.25f) + 1) + 8);
        const int least = 100 + (int)ceilf(4 * log2f(peak / 165000.0f) );
        if (s > 250) s = 250;
        while (s > least && s > 1 && aac_try(x + at, n, s, q + at) > allowed) s--;
        aac_try(x + at, n, s, q + at);
        int top = 0;
        for (int k = at; k < at + n; k++) { int m = q[k] < 0 ? -q[k] : q[k]; if (m > top) top = m; }
        if (!top) continue;
        sf[i] = s;
        int best = INT32_MAX;
        for (int k = 1; k <= 11; k++) {
            if (AAC_TOP[k] < top && k < 11) continue;
            int cost = 0;
            for (int j = at; j < at + n; j += k <= 4 ? 4 : 2) cost += aac_code(k, q + j, NULL);
            if (cost < best) { best = cost; book[i] = k; }
        }
    }
    // One step to the next is at most 60.
    int first = 100;
    for (int i = 0; i < AAC_BANDS; i++) if (book[i]) { first = sf[i]; break; }
    last = first;
    for (int i = 0; i < AAC_BANDS; i++) if (book[i]) {
        if (sf[i] > last + 60) {
            sf[i] = last + 60;
            aac_try(x + AAC_EDGE[i], AAC_EDGE[i + 1] - AAC_EDGE[i], sf[i], q + AAC_EDGE[i]);
            book[i] = 11;
        } else if (sf[i] < last - 60) {
            sf[i] = last - 60;
            aac_try(x + AAC_EDGE[i], AAC_EDGE[i + 1] - AAC_EDGE[i], sf[i], q + AAC_EDGE[i]);
            book[i] = 11;
        }
        last = sf[i];
    }
    bits_put(b, (uint32_t)first, 8);
    for (int i = 0; i < AAC_BANDS;) {
        int n = 1;
        while (i + n < AAC_BANDS && book[i + n] == book[i]) n++;
        bits_put(b, (uint32_t)book[i], 4);
        int left = n;
        while (left >= 31) { bits_put(b, 31, 5); left -= 31; }
        bits_put(b, (uint32_t)left, 5);
        i += n;
    }
    last = first;
    for (int i = 0; i < AAC_BANDS; i++) if (book[i]) { const uint32_t e = AAC_SCALE[sf[i] - last + 60]; bits_put(b, e >> 5, (int)(e & 31)); last = sf[i]; }
    bits_put(b, 0, 3);
    for (int i = 0; i < AAC_BANDS; i++) if (book[i]) for (int k = AAC_EDGE[i]; k < AAC_EDGE[i + 1]; k += book[i] <= 4 ? 4 : 2) aac_code(book[i], q + k, b);
}
// The `n`th 1024 samples, with those before them.
static void aac_frame(const Aac *a, Bits *b, const float *pcm, uint64_t samples, uint32_t n) {
    float in[2][2048], x[2][1024], sides = 0, middle = 0;
    for (int i = 0; i < 2048; i++) {
        const int64_t at = ((int64_t)n - 1) * 1024 + i;
        for (int k = 0; k < 2; k++) in[k][i] = at >= 0 && (uint64_t)at < samples ? pcm[2 * at + k] * 32767.0f : 0;
    }
    for (int k = 0; k < 2; k++) aac_mdct(a, in[k], x[k]);
    for (int i = 0; i < 1024; i++) { const float m = x[0][i] + x[1][i], s = x[0][i] - x[1][i]; middle += m * m; sides += s * s; }
    const bool joint = sides < middle * 0.15f || middle < sides * 0.15f;
    if (joint) for (int i = 0; i < 1024; i++) { const float m = (x[0][i] + x[1][i]) * 0.5f, s = (x[0][i] - x[1][i]) * 0.5f; x[0][i] = m; x[1][i] = s; }
    // A block may not be longer than 1536 bytes.
    for (float loose = 1; loose < 1e5f; loose *= 2) {
        b->n = 0;
        bits_put(b, 1, 3); bits_put(b, 0, 4); bits_put(b, 1, 1);
        bits_put(b, 0, 4); bits_put(b, AAC_BANDS, 6); bits_put(b, 0, 1); bits_put(b, joint ? 2 : 0, 2);
        aac_channel(b, x[0], loose);
        aac_channel(b, x[1], loose);
        bits_put(b, 7, 3);
        if (b->left) bits_put(b, 0, 8 - b->left);
        if (b->n <= 1536) break;
    }
}

// MP4.

static bool list_add(ReelList *l, uint32_t size, uint32_t at) {
    if (l->n == l->cap) {
        uint32_t cap = l->cap ? l->cap * 2 : 1024;
        uint32_t *s = realloc(l->size, cap * 4);
        if (s) l->size = s;
        uint32_t *a = realloc(l->at, cap * 4);
        if (a) l->at = a;
        if (!s || !a) return false;
        l->cap = cap;
    }
    l->size[l->n] = size;
    l->at[l->n++] = at;
    return true;
}
static void mp4_u32(Bits *b, uint32_t v) { for (int i = 24; i >= 0; i -= 8) bits_byte(b, (uint8_t)(v >> i)); }
static void mp4_u16(Bits *b, uint32_t v) { bits_byte(b, (uint8_t)(v >> 8)); bits_byte(b, (uint8_t)v); }
static void mp4_zero(Bits *b, int n) { while (n-- > 0) bits_byte(b, 0); }
static size_t mp4_open(Bits *b, const char *kind) { size_t at = b->n; mp4_u32(b, 0); bits_raw(b, kind, 4); return at; }
static void mp4_shut(Bits *b, size_t at) { if (!b->bad) for (int i = 0; i < 4; i++) b->b[at + (size_t)i] = (uint8_t)((b->n - at) >> (24 - 8 * i)); }
static void mp4_turn(Bits *b) { static const uint32_t M[9] = {0x10000, 0, 0, 0, 0x10000, 0, 0, 0, 0x40000000}; for (int i = 0; i < 9; i++) mp4_u32(b, M[i]); }
static void mp4_track(Bits *b, const Reel *r, bool sound, const ReelList *l, uint32_t length_ms, const Bits *sps, const Bits *pps) {
    const uint32_t scale = sound ? REEL_RATE : REEL_FPS, step = sound ? 1024 : 1;
    size_t trak = mp4_open(b, "trak"), at = mp4_open(b, "tkhd");
    mp4_u32(b, 3); mp4_zero(b, 8); mp4_u32(b, sound ? 2 : 1); mp4_zero(b, 4); mp4_u32(b, length_ms); mp4_zero(b, 12);
    mp4_u16(b, sound ? 0x100 : 0); mp4_zero(b, 2);
    mp4_turn(b);
    mp4_u32(b, sound ? 0 : (uint32_t)r->w << 16); mp4_u32(b, sound ? 0 : (uint32_t)r->h << 16);
    mp4_shut(b, at);
    if (sound) {
        // The first block only sets the next one up.
        at = mp4_open(b, "edts");
        size_t in = mp4_open(b, "elst");
        mp4_u32(b, 0); mp4_u32(b, 1); mp4_u32(b, length_ms); mp4_u32(b, 1024); mp4_u32(b, 0x10000);
        mp4_shut(b, in); mp4_shut(b, at);
    }
    size_t mdia = mp4_open(b, "mdia");
    at = mp4_open(b, "mdhd"); mp4_zero(b, 12); mp4_u32(b, scale); mp4_u32(b, l->n * step); mp4_u32(b, 0x55C40000); mp4_shut(b, at);
    at = mp4_open(b, "hdlr"); mp4_zero(b, 8); bits_raw(b, sound ? "soun" : "vide", 4); mp4_zero(b, 12); bits_raw(b, "BitChord", 9); mp4_shut(b, at);
    size_t minf = mp4_open(b, "minf");
    at = mp4_open(b, sound ? "smhd" : "vmhd"); mp4_u32(b, sound ? 0 : 1); mp4_zero(b, sound ? 4 : 8); mp4_shut(b, at);
    at = mp4_open(b, "dinf");
    size_t in = mp4_open(b, "dref"); mp4_u32(b, 0); mp4_u32(b, 1); mp4_u32(b, 12); bits_raw(b, "url ", 4); mp4_u32(b, 1); mp4_shut(b, in); mp4_shut(b, at);
    size_t stbl = mp4_open(b, "stbl"), stsd = mp4_open(b, "stsd");
    mp4_u32(b, 0); mp4_u32(b, 1);
    at = mp4_open(b, sound ? "mp4a" : "avc1");
    mp4_zero(b, 6); mp4_u16(b, 1);
    if (sound) {
        mp4_zero(b, 8); mp4_u16(b, 2); mp4_u16(b, 16); mp4_zero(b, 4); mp4_u32(b, (uint32_t)REEL_RATE << 16);
        in = mp4_open(b, "esds");
        static const uint8_t ES[] = {0, 0, 0, 0, 3, 25, 0, 2, 0, 4, 17, 0x40, 0x15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 2, 0x11, 0x90, 6, 1, 2};
        bits_raw(b, ES, sizeof ES);
        mp4_shut(b, in);
    } else {
        mp4_zero(b, 16); mp4_u16(b, (uint32_t)r->w); mp4_u16(b, (uint32_t)r->h); mp4_u32(b, 0x480000); mp4_u32(b, 0x480000); mp4_zero(b, 4); mp4_u16(b, 1);
        mp4_zero(b, 32); mp4_u16(b, 24); mp4_u16(b, 0xFFFF);
        in = mp4_open(b, "avcC");
        static const uint8_t C[] = {1, 0x42, 0xC0, 0x28, 0xFF, 0xE1};
        bits_raw(b, C, sizeof C); bits_raw(b, sps->b, sps->n); bits_byte(b, 1); bits_raw(b, pps->b, pps->n);
        mp4_shut(b, in);
    }
    mp4_shut(b, at); mp4_shut(b, stsd);
    at = mp4_open(b, "stts"); mp4_u32(b, 0); mp4_u32(b, 1); mp4_u32(b, l->n); mp4_u32(b, step); mp4_shut(b, at);
    if (!sound) {
        at = mp4_open(b, "stss"); mp4_u32(b, 0); mp4_u32(b, (l->n + REEL_GOP - 1) / REEL_GOP);
        for (uint32_t i = 0; i < l->n; i += REEL_GOP) mp4_u32(b, i + 1);
        mp4_shut(b, at);
    }
    at = mp4_open(b, "stsc"); mp4_u32(b, 0); mp4_u32(b, 1); mp4_u32(b, 1); mp4_u32(b, 1); mp4_u32(b, 1); mp4_shut(b, at);
    at = mp4_open(b, "stsz"); mp4_u32(b, 0); mp4_u32(b, 0); mp4_u32(b, l->n); for (uint32_t i = 0; i < l->n; i++) mp4_u32(b, l->size[i]); mp4_shut(b, at);
    at = mp4_open(b, "stco"); mp4_u32(b, 0); mp4_u32(b, l->n); for (uint32_t i = 0; i < l->n; i++) mp4_u32(b, l->at[i]); mp4_shut(b, at);
    mp4_shut(b, stbl); mp4_shut(b, minf); mp4_shut(b, mdia); mp4_shut(b, trak);
}

static bool reel_write(Reel *r) {
    FILE *f = fopen(r->path, "wb");
    if (!f) return false;
    Bits b = {0}, out = {0}, sps = {0}, pps = {0};
    ReelList seen = {0}, heard = {0};
    Aac *aac = malloc(sizeof *aac);
    float *row = malloc((size_t)r->mw * 16 * sizeof *row);
    bool ok = aac && row;
    if (ok) { aac_init(aac); reel_yuv(r->rgba, r->w, r->h, r->mw * 16, r->mh * 16, r->base); }
    h264_heads(r, &b, &sps, &pps);
    static const uint8_t HEAD[] = {0, 0, 0, 28, 'f', 't', 'y', 'p', 'm', 'p', '4', '2', 0, 0, 0, 0, 'm', 'p', '4', '2', 'i', 's', 'o', 'm', 'a', 'v', 'c', '1', 0, 0, 0, 0, 'm', 'd', 'a', 't'};
    ok = ok && fwrite(HEAD, 1, sizeof HEAD, f) == sizeof HEAD;
    uint32_t at = sizeof HEAD;
    const uint32_t frames = (uint32_t)(r->ms * REEL_FPS / 1000), blocks = r->samples ? (uint32_t)((r->samples + 2047) / 1024) : 0;
    for (uint32_t i = 0; ok && i < frames; i++) {
        if (atomic_load(&r->stop)) { ok = false; break; }
        reel_paint(r, (int64_t)i * 1000 / REEL_FPS, row);
        out.n = 0;
        h264_frame(r, &b, &out, i);
        memcpy(r->was, r->src, (size_t)(r->mw * r->mh * 384));
        ok = !b.bad && !out.bad && list_add(&seen, (uint32_t)out.n, at) && fwrite(out.b, 1, out.n, f) == out.n;
        at += (uint32_t)out.n;
        while (ok && heard.n < blocks && ((uint64_t)heard.n * 1024 * REEL_FPS <= (uint64_t)(i + 1) * REEL_RATE || i + 1 == frames)) {
            aac_frame(aac, &b, r->pcm, r->samples, heard.n);
            ok = !b.bad && list_add(&heard, (uint32_t)b.n, at) && fwrite(b.b, 1, b.n, f) == b.n;
            at += (uint32_t)b.n;
        }
        ok = ok && at < 0x70000000;
        atomic_store(&r->done, (int)((uint64_t)(i + 1) * 99 / frames));
    }
    if (ok) {
        const uint32_t ms = (uint32_t)((uint64_t)frames * 1000 / REEL_FPS), mdat = at - 28;
        b.n = 0;
        size_t moov = mp4_open(&b, "moov"), mvhd = mp4_open(&b, "mvhd");
        mp4_zero(&b, 12); mp4_u32(&b, 1000); mp4_u32(&b, ms); mp4_u32(&b, 0x10000); mp4_u16(&b, 0x100); mp4_zero(&b, 10); mp4_turn(&b); mp4_zero(&b, 24); mp4_u32(&b, blocks ? 3 : 2);
        mp4_shut(&b, mvhd);
        mp4_track(&b, r, false, &seen, ms, &sps, &pps);
        if (blocks) mp4_track(&b, r, true, &heard, ms, NULL, NULL);
        mp4_shut(&b, moov);
        const uint8_t size[4] = {(uint8_t)(mdat >> 24), (uint8_t)(mdat >> 16), (uint8_t)(mdat >> 8), (uint8_t)mdat};
        ok = !b.bad && frames > 0 && fwrite(b.b, 1, b.n, f) == b.n && fseek(f, 28, SEEK_SET) == 0 && fwrite(size, 1, 4, f) == 4;
    }
    ok = fclose(f) == 0 && ok;
    if (!ok) remove(r->path);
    free(b.b); free(out.b); free(sps.b); free(pps.b); free(seen.size); free(seen.at); free(heard.size); free(heard.at); free(aac); free(row);
    return ok;
}
#if defined(_WIN32)
static DWORD WINAPI reel_run(void *p) { Reel *r = p; atomic_store(&r->done, reel_write(r) ? 101 : -1); return 0; }
#else
static void *reel_run(void *p) { Reel *r = p; atomic_store(&r->done, reel_write(r) ? 101 : -1); return NULL; }
#endif

void bc_reel_close(void) {
    Reel *r = reel;
    if (!r) return;
    reel = NULL;
    atomic_store(&r->stop, 1);
#if defined(_WIN32)
    if (r->runs) { WaitForSingleObject(r->thread, INFINITE); CloseHandle(r->thread); }
#else
    if (r->runs) pthread_join(r->thread, NULL);
#endif
    for (uint32_t i = 0; i < r->n_pieces; i++) free(r->pieces[i].mask);
    free(r->pieces); free(r->lines); free(r->base); free(r->src); free(r->was); free(r->rec); free(r->nnz); free(r->rgba); free(r->pcm); free(r->path);
    free(r);
}
bool bc_reel_open(uint32_t w, uint32_t h, const uint8_t *rgba, size_t n) {
    bc_reel_close();
    if (w < 16 || h < 16 || w > 1920 || h > 1920 || w & 1 || h & 1 || n != (size_t)w * h * 4) return false;
    Reel *r = calloc(1, sizeof *r);
    if (!r) return false;
    r->w = (int)w; r->h = (int)h; r->mw = (r->w + 15) / 16; r->mh = (r->h + 15) / 16;
    const size_t size = (size_t)(r->mw * r->mh) * 384;
    r->base = malloc(size); r->src = malloc(size); r->was = calloc(1, size); r->rec = calloc(1, size); r->nnz = calloc((size_t)(r->mw * r->mh), 24); r->rgba = malloc(n);
    reel = r;
    if (!r->base || !r->src || !r->was || !r->rec || !r->nnz || !r->rgba) { bc_reel_close(); return false; }
    memcpy(r->rgba, rgba, n);
    return true;
}
bool bc_reel_line(int64_t from, int64_t to) {
    if (!reel || reel->runs) return false;
    ReelLine *l = realloc(reel->lines, (reel->n_lines + 1) * sizeof *l);
    if (!l) return false;
    reel->lines = l;
    l[reel->n_lines++] = (ReelLine){from, to};
    if (to > reel->ms) reel->ms = to;
    return true;
}
// Keeps what was drawn in white on nothing, as far as it was drawn at all.
static bool reel_keep(const uint8_t *px, int x, int y, int w, int h, float alpha, int64_t from, int64_t to) {
    Reel *r = reel;
    ReelPiece *p = realloc(r->pieces, (r->n_pieces + 1) * sizeof *p);
    if (!p) return false;
    r->pieces = p;
    int x0 = w, x1 = 0, y0 = h, y1 = 0;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) if (px[4 * (j * w + i)] && x + i >= 0 && x + i < r->w && y + j >= 0 && y + j < r->h) {
        if (i < x0) x0 = i;
        if (i >= x1) x1 = i + 1;
        if (j < y0) y0 = j;
        if (j >= y1) y1 = j + 1;
    }
    if (x1 <= x0 || y1 <= y0) return true;
    ReelPiece q = {.x = x + x0, .y = y + y0, .w = x1 - x0, .h = y1 - y0, .line = (int)r->n_lines - 1, .alpha = alpha, .from = from, .to = to, .sings = to > from};
    if (!(q.mask = malloc((size_t)(q.w * q.h)))) return false;
    for (int j = 0; j < q.h; j++) for (int i = 0; i < q.w; i++) q.mask[j * q.w + i] = px[4 * ((j + y0) * w + i + x0)];
    p[r->n_pieces++] = q;
    return true;
}
// Letters of the line added last. With `to` after `from` they light up from left to right in that time.
bool bc_reel_words(const uint8_t *text, size_t len, float x, float y, float px, uint32_t face, float track, float alpha, int64_t from, int64_t to) {
    if (!reel || reel->runs || !reel->n_lines || px < 1 || px > 400) return false;
    const int left = (int)floorf(x) - (int)px / 4 - 2, w = (int)ceilf(bc_ink_width(text, len, px, face, track)) + (int)px / 2 + 6, h = (int)(px * 1.7f), top = (int)floorf(y - px * 1.2f);
    if (w > 4000) return false;
    uint8_t *b = calloc((size_t)w * (size_t)h, 4);
    if (!b) return false;
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++) b[4 * i + 3] = 255;
    bool ok = bc_ink_draw(b, (size_t)w * (size_t)h * 4, (uint32_t)w, (uint32_t)h, text, len, x - (float)left, y - (float)top, px, face, track, 0xFFFFFF, 1);
    ok = ok && reel_keep(b, left, top, w, h, alpha, from, to);
    free(b);
    return ok;
}
bool bc_reel_dot(float cx, float cy, float radius, int64_t from, int64_t to) {
    if (!reel || reel->runs || !reel->n_lines || radius < 1 || radius > 200) return false;
    const int side = (int)(radius * 2) + 4, left = (int)floorf(cx) - side / 2, top = (int)floorf(cy) - side / 2;
    uint8_t *b = calloc((size_t)side * (size_t)side, 4);
    if (!b) return false;
    for (int i = 0; i < side * side; i++) b[4 * i + 3] = 255;
    bc_ink_box(b, (size_t)side * (size_t)side * 4, (uint32_t)side, (uint32_t)side, cx - (float)left, cy - (float)top, radius * 2, radius * 2, radius, 0, 0xFFFFFF, 1, NULL, 0, 0);
    const bool ok = reel_keep(b, left, top, side, side, 1, from, to);
    free(b);
    return ok;
}
// The song under it: 48000 a second, left and right in turn.
bool bc_reel_sound(const float *pcm, size_t n) {
    if (!reel || reel->runs) return false;
    free(reel->pcm);
    reel->samples = n / 2;
    if (!(reel->pcm = malloc(n * sizeof *pcm + 1))) { reel->samples = 0; return false; }
    memcpy(reel->pcm, pcm, n * sizeof *pcm);
    return true;
}
// The picture `t` milliseconds in, or with everything lit when that is below 0. `by` points each way become one.
bool bc_reel_look(int64_t t, uint32_t by, uint8_t *out, size_t n) {
    Reel *r = reel;
    if (!r || !by || by > 8 || n != (size_t)(r->w / (int)by) * (size_t)(r->h / (int)by) * 4) return false;
    float *row = malloc((size_t)r->w * sizeof *row);
    uint8_t *rgba = by == 1 ? out : malloc((size_t)r->w * (size_t)r->h * 4);
    const bool ok = row && rgba;
    if (ok) memcpy(rgba, r->rgba, (size_t)r->w * (size_t)r->h * 4);
    for (uint32_t i = 0; ok && i < r->n_pieces; i++) {
        const ReelPiece *p = &r->pieces[i];
        reel_columns(r, p, t, row);
        for (int y = 0; y < p->h; y++) for (int x = 0; x < p->w; x++) {
            const float a = row[x] * (float)p->mask[y * p->w + x] / 255.0f;
            uint8_t *d = &rgba[4 * ((p->y + y) * r->w + p->x + x)];
            if (a > 0) for (int k = 0; k < 3; k++) d[k] = (uint8_t)((float)d[k] + (255.0f - (float)d[k]) * a + 0.5f);
        }
    }
    if (ok && by > 1) {
        const uint32_t w = (uint32_t)r->w / by, h = (uint32_t)r->h / by;
        for (uint32_t y = 0; y < h; y++) for (uint32_t x = 0; x < w; x++) for (uint32_t k = 0; k < 4; k++) {
            uint32_t all = 0;
            for (uint32_t j = 0; j < by; j++) for (uint32_t i = 0; i < by; i++) all += rgba[4 * ((y * by + j) * (uint32_t)r->w + x * by + i) + k];
            out[4 * (y * w + x) + k] = (uint8_t)(all / (by * by));
        }
    }
    if (by > 1) free(rgba);
    free(row);
    return ok;
}
bool bc_reel_start(const uint8_t *path, size_t len) {
    Reel *r = reel;
    if (!r || r->runs || r->ms <= 0 || !(r->path = malloc(len + 1))) return false;
    memcpy(r->path, path, len);
    r->path[len] = 0;
#if defined(_WIN32)
    r->runs = (r->thread = CreateThread(NULL, 4 << 20, reel_run, r, 0, NULL)) != NULL;
#else
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 4 << 20);
    r->runs = pthread_create(&r->thread, &a, reel_run, r) == 0;
    pthread_attr_destroy(&a);
#endif
    return r->runs;
}
// How far the film is, in hundredths; 101 when it is there, and -1 when there is none.
int32_t bc_reel_done(void) { return reel && reel->runs ? atomic_load(&reel->done) : -1; }
