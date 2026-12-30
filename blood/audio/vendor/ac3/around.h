// What the files here need of the rest of FFmpeg, written for BitChord and made for them alone: reading bits, the few loops over
// samples, and the transform. Reading past the end gives zeros.
#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_SQRT1_2
#define M_SQRT1_2 0.70710678118654752440
#endif
#ifndef M_SQRT2
#define M_SQRT2 1.41421356237309504880
#endif
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define USE_FIXED 0
#define av_cold
#define av_always_inline inline
#define DECLARE_ALIGNED(n, t, v) t v
#define FFMIN(a, b) ((a) < (b) ? (a) : (b))
#define FFMAX(a, b) ((a) > (b) ? (a) : (b))
#define FFSWAP(t, a, b) do { t swap_ = b; b = a; a = swap_; } while (0)
#define FF_ARRAY_ELEMS(a) (sizeof(a) / sizeof((a)[0]))
#define AVERROR(e) (-(e))
#define AVERROR_INVALIDDATA (-100001)
#define AVERROR_PATCHWELCOME (-100002)
#define av_log(...) ((void)0)
#define avpriv_request_sample(...) ((void)0)
#define av_assert0(x) do { if (!(x)) return; } while (0)
#define av_malloc_array(n, size) calloc(n, size)
#define AV_INPUT_BUFFER_PADDING_SIZE 64
enum { AV_LOG_ERROR, AV_LOG_WARNING, AV_LOG_DEBUG };
enum { CONFIG_EAC3_DECODER = 1 };

enum {
    AAC_AC3_PARSE_ERROR_SYNC = -11, AAC_AC3_PARSE_ERROR_BSID, AAC_AC3_PARSE_ERROR_SAMPLE_RATE, AAC_AC3_PARSE_ERROR_FRAME_SIZE,
    AAC_AC3_PARSE_ERROR_FRAME_TYPE, AAC_AC3_PARSE_ERROR_CRC, AAC_AC3_PARSE_ERROR_CHANNEL_CFG,
};

// Places of loudspeakers.
#define AV_CH_BACK_CENTER (1ULL << 8)
#define AV_CH_BACK_LEFT (1ULL << 4)
#define AV_CH_BACK_RIGHT (1ULL << 5)
#define AV_CH_FRONT_CENTER (1ULL << 2)
#define AV_CH_FRONT_LEFT (1ULL << 0)
#define AV_CH_FRONT_LEFT_OF_CENTER (1ULL << 6)
#define AV_CH_FRONT_RIGHT (1ULL << 1)
#define AV_CH_FRONT_RIGHT_OF_CENTER (1ULL << 7)
#define AV_CH_LOW_FREQUENCY (1ULL << 3)
#define AV_CH_LOW_FREQUENCY_2 (1ULL << 35)
#define AV_CH_SIDE_LEFT (1ULL << 9)
#define AV_CH_SIDE_RIGHT (1ULL << 10)
#define AV_CH_SURROUND_DIRECT_LEFT (1ULL << 33)
#define AV_CH_SURROUND_DIRECT_RIGHT (1ULL << 34)
#define AV_CH_TOP_BACK_LEFT (1ULL << 15)
#define AV_CH_TOP_BACK_RIGHT (1ULL << 17)
#define AV_CH_TOP_CENTER (1ULL << 11)
#define AV_CH_TOP_FRONT_CENTER (1ULL << 13)
#define AV_CH_TOP_FRONT_LEFT (1ULL << 12)
#define AV_CH_TOP_FRONT_RIGHT (1ULL << 14)
#define AV_CH_WIDE_LEFT (1ULL << 31)
#define AV_CH_WIDE_RIGHT (1ULL << 32)

static inline int av_clip(int x, int low, int high) { return x < low ? low : x > high ? high : x; }
static inline unsigned av_clip_uintp2(int x, int bits) { return (unsigned)av_clip(x, 0, (1 << bits) - 1); }
static inline int MULH(int a, int b) { return (int)((int64_t)a * b >> 32); }
static inline float av_clipf(float x, float low, float high) { return x < low ? low : x > high ? high : x; }
static inline int av_popcount64(uint64_t x) { int n = 0; for (; x; x &= x - 1) n++; return n; }
static inline int av_log2(unsigned x) { return 31 - __builtin_clz(x | 1); }

typedef struct { const uint8_t *data; size_t at, end; } GetBitContext;  // in bits
static inline int init_get_bits8(GetBitContext *g, const uint8_t *data, int bytes) {
    if (bytes < 0) return AVERROR_INVALIDDATA;
    *g = (GetBitContext){ data, 0, (size_t)bytes * 8 };
    return 0;
}
static inline uint32_t show_bits_long(const GetBitContext *g, int n) {
    if (!n) return 0;
    uint64_t x = 0;
    for (size_t i = 0, at = g->at >> 3; i < 5; i++, at++) x = x << 8 | (at < g->end >> 3 ? g->data[at] : 0);
    return (uint32_t)(x << (24 + (g->at & 7)) >> (64 - n));
}
static inline void skip_bits_long(GetBitContext *g, int n) { g->at = n < 0 || (size_t)n > g->end - g->at ? g->end : g->at + (size_t)n; }
static inline void skip_bits(GetBitContext *g, int n) { skip_bits_long(g, n); }
static inline unsigned get_bits(GetBitContext *g, int n) { unsigned x = show_bits_long(g, n); skip_bits_long(g, n); return x; }
static inline unsigned get_bits1(GetBitContext *g) { return get_bits(g, 1); }
static inline void skip_bits1(GetBitContext *g) { skip_bits_long(g, 1); }
static inline int get_sbits(GetBitContext *g, int n) { return n ? (int)(get_bits(g, n) << (32 - n)) >> (32 - n) : 0; }

// The noise where nothing was said: FFmpeg's, as it starts there.
typedef struct { uint32_t state[64]; unsigned index; } AVLFG;
static const uint32_t FIRST_NOISE[64] = {
    0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x3b376b5e, 0xf56be763,
    0xcba2a7fc, 0x9751b2c7, 0x5b1fe69a, 0x860b05af, 0x2b2650ca, 0x92a97fb0, 0x7315e8eb, 0x8b6287a3, 0x2ddbd8b3, 0x1d098ca2,
    0x6a65b478, 0xc9b22db4, 0x9637fbcf, 0xd4427934, 0xb390e2b5, 0x92a84d32, 0x2110b086, 0x25a9182f, 0x239295f1, 0xc6f846f7,
    0x5c5b3a51, 0xe6a7ba34, 0xd6597325, 0xa537e3df, 0xcb80e534, 0xeaecf2dc, 0x9bbb6bd1, 0x2ea8bd11, 0x8c06ce60, 0x6859af1d,
    0xf159f64e, 0xc213bd06, 0x2a5d7785, 0xe621dc54, 0xb8cb9a8e, 0xe6a491f8, 0x85d7df25, 0x917d9aee, 0xb156c513, 0x5bd929dd,
    0xf6a9dab1, 0xc3ec5f2a, 0x5215230d, 0xe2b677d7, 0x701e36e7, 0x5405e2c7, 0xddcb3ae2, 0x95b866ea, 0x1eb13c9a, 0x346646c2,
    0x8ba48526, 0xb325e9bf, 0x29f07d49, 0xc986cf38,
};
static inline uint32_t av_lfg_get(AVLFG *c) {
    uint32_t a = c->state[c->index & 63] = c->state[(c->index - 24) & 63] + c->state[(c->index - 55) & 63];
    c->index++;
    return a;
}

// The transform back to samples, of 128 or 256 values. It is a DCT-IV read backwards, over a complex Fourier transform of half as many.
typedef struct { float turn[128][2], root[64][2]; uint8_t place[128]; int n; } Turn;
static void turn_init(Turn *t, int n) {
    int half = n / 2, bits = av_log2((unsigned)half);
    t->n = n;
    for (int i = 0; i < half; i++) {
        double a = -M_PI * (8 * i + 1) / (8.0 * n);
        t->turn[i][0] = (float)cos(a);
        t->turn[i][1] = (float)sin(a);
        t->place[i] = 0;
        for (int b = 0; b < bits; b++) if (i & 1 << b) t->place[i] |= (uint8_t)(1 << (bits - 1 - b));
    }
    for (int i = 0; i < half / 2; i++) {
        t->root[i][0] = (float)cos(-2 * M_PI * i / half);
        t->root[i][1] = (float)sin(-2 * M_PI * i / half);
    }
}
static void turn_back(const Turn *t, float *out, const float *in) {
    int n = t->n, half = n / 2;
    float x[128][2];
    for (int i = 0; i < half; i++) {
        float re = in[2 * i], im = in[n - 1 - 2 * i], c = t->turn[i][0], s = t->turn[i][1];
        float *to = x[t->place[i]];
        to[0] = re * c - im * s;
        to[1] = re * s + im * c;
    }
    for (int size = 2; size <= half; size *= 2)
        for (int from = 0; from < half; from += size)
            for (int i = 0; i < size / 2; i++) {
                const float *w = t->root[i * (half / size)];
                float *a = x[from + i], *b = x[from + i + size / 2];
                float re = b[0] * w[0] - b[1] * w[1], im = b[0] * w[1] + b[1] * w[0];
                b[0] = a[0] - re; b[1] = a[1] - im;
                a[0] += re; a[1] += im;
            }
    for (int i = 0; i < half; i++) {
        float c = t->turn[i][0], s = t->turn[i][1];
        out[n - 1 - 2 * i] = x[i][0] * c - x[i][1] * s;
        out[2 * i] = -(x[i][0] * s + x[i][1] * c);
    }
}

static void vector_fmul_window(float *dst, const float *src0, const float *src1, const float *win, int len) {
    for (int i = 0, j = 2 * len - 1; i < len; i++, j--) {
        float s0 = src0[i], s1 = src1[j - len], wi = win[i], wj = win[j];
        dst[i] = s0 * wj - s1 * wi;
        dst[j] = s0 * wi + s1 * wj;
    }
}
// `n` values that make the window rise.
static void window_init(float *w, double alpha, int n) {
    double sum = 0, scale = 0, alpha2 = 4 * (alpha * M_PI / n) * (alpha * M_PI / n), all[129];
    for (int i = 0; i <= n / 2; i++) {
        double x = alpha2 * i * (n - i) / 4, term = 1, bessel = 1;
        for (int k = 1; k < 60; k++) { term *= x / ((double)k * k); bessel += term; }
        all[i] = bessel;
        scale += bessel * (1 + (i && i < n / 2));
    }
    scale = 1 / (scale + 1);
    for (int i = 0; i < n; i++) { sum += all[i <= n / 2 ? i : n - i]; w[i] = (float)sqrt(sum * scale); }
}
