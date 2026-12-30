// Apple Lossless, after the format's description and reference (github.com/macosforge/alac). The settings are the
// 24 bytes its "alac" box holds. Files can be damaged: nothing is read past the packet, and nothing written past
// the samples a packet may have.
enum { ALAC_FRAMES = 4096, ALAC_SIDES = 6 };

typedef struct {
    uint32_t frames, bits, pb, mb, kb, channels, rate;
    int32_t pred[ALAC_FRAMES], side[2][ALAC_FRAMES];
    uint16_t low[ALAC_FRAMES * 2];
    int32_t *whole;  // where the samples go as they are too, at the top of 32 bits, or NULL
} Alac;

typedef struct { const uint8_t *b; size_t bits, at; } Bits;  // `at` past `bits` is an error; it reads as zeros

static uint32_t bits_peek(const Bits *r, uint32_t n) {
    uint64_t v = 0;
    size_t from = r->at / 8;
    for (size_t i = 0; i < 5; i++) v = v << 8 | (from + i < r->bits / 8 ? r->b[from + i] : 0);
    return n ? (uint32_t)(v >> (40 - r->at % 8 - n)) & (n == 32 ? UINT32_MAX : (1u << n) - 1) : 0;
}
static uint32_t bits_take(Bits *r, uint32_t n) { uint32_t v = bits_peek(r, n); r->at += n; return v; }
static int32_t sign_wide(uint32_t v, uint32_t bits) { return (int32_t)(v << (32 - bits)) >> (32 - bits); }

// One number of the entropy coder: up to eight ones and a zero, then a remainder; or nine ones and it plain.
static uint32_t alac_number(Bits *r, uint32_t m, uint32_t k, uint32_t plain) {
    uint32_t ones = 0;
    while (ones < 9 && bits_peek(r, 1)) { ones++; r->at++; }
    if (ones == 9) return bits_take(r, plain);
    r->at++;
    uint32_t v = bits_peek(r, k);
    if (v >= 2) { r->at += k; return ones * m + v - 1; }
    r->at += k - 1;
    return ones * m;
}

static bool alac_residue(const Alac *a, Bits *r, int32_t *out, uint32_t n, uint32_t bits, uint32_t pb) {
    uint32_t mean = a->mb, wide = (1u << a->kb) - 1, zero = 0;
    for (uint32_t c = 0; c < n;) {
        uint32_t k = 31 - (uint32_t)__builtin_clz((mean >> 9) + 3);
        if (k > a->kb) k = a->kb;
        uint32_t got = alac_number(r, (1u << k) - 1, k, bits), v = got + zero;
        if (r->at > r->bits) return false;
        out[c++] = v & 1 ? (int32_t)(0u - (v + 1) / 2) : (int32_t)(v / 2);
        mean = pb * v + mean - (pb * mean >> 9);
        if (got > 0xFFFF) mean = 0xFFFF;
        zero = 0;
        // After quiet comes a count of zeros.
        if (mean << 2 < 512 && c < n) {
            k = (mean ? (uint32_t)__builtin_clz(mean) : 32) - 24 + (mean + 16) / 64;
            uint32_t run = alac_number(r, ((1u << k) - 1) & wide, k, 16);
            if (r->at > r->bits || run > n - c) return false;
            memset(out + c, 0, run * sizeof *out);
            c += run;
            zero = run < 0xFFFF;
            mean = 0;
        }
    }
    return true;
}

// Turns what was left over by the predictor back into samples. The coefficients learn on the way.
static void alac_predict(const int32_t *in, int32_t *out, uint32_t n, int16_t *coef, uint32_t order, uint32_t bits, uint32_t shift) {
    out[0] = in[0];
    if (!order) { memmove(out, in, n * sizeof *out); return; }
    if (order == 31) {
        for (uint32_t i = 1; i < n; i++) out[i] = sign_wide((uint32_t)in[i] + (uint32_t)out[i - 1], bits);
        return;
    }
    for (uint32_t i = 1; i <= order && i < n; i++) out[i] = sign_wide((uint32_t)in[i] + (uint32_t)out[i - 1], bits);
    for (uint32_t i = order + 1; i < n; i++) {
        int32_t top = out[i - order - 1], left = in[i];
        uint32_t sum = shift ? 1u << (shift - 1) : 0;
        for (uint32_t k = 0; k < order; k++) sum += (uint32_t)coef[k] * ((uint32_t)out[i - 1 - k] - (uint32_t)top);
        out[i] = sign_wide((uint32_t)left + (uint32_t)top + (uint32_t)((int32_t)sum >> shift), bits);
        int sign = (left > 0) - (left < 0);
        for (uint32_t k = order; sign && k-- > 0;) {
            int32_t d = (int32_t)((uint32_t)top - (uint32_t)out[i - 1 - k]);
            int s = (d > 0) - (d < 0);
            coef[k] = (int16_t)(coef[k] - sign * s);
            uint32_t size = s < 0 ? 0u - (uint32_t)d : (uint32_t)d;
            int32_t part = (int32_t)(sign > 0 ? size : 0u - size) >> shift;
            left = (int32_t)((uint32_t)left - (order - k) * (uint32_t)part);
            if (sign > 0 ? left <= 0 : left >= 0) break;
        }
    }
}

// Reads the settings. False for what this can't play.
static bool alac_init(Alac *a, const uint8_t *b, size_t len) {
    if (len < 24 || b[4]) return false;
    a->whole = NULL;
    a->frames = be32(b);
    a->bits = b[5];
    a->pb = b[6];
    a->mb = b[7];
    a->kb = b[8];
    a->channels = b[9];
    a->rate = be32(b + 20);
    return a->frames && a->frames <= ALAC_FRAMES && (a->bits == 16 || a->bits == 20 || a->bits == 24 || a->bits == 32) && a->kb && a->kb <= 16
        && a->channels && a->channels <= ALAC_SIDES;
}

// Decodes a packet into `out`, its channels in turn, and says how many frames there are. 0 is a bad packet.
static uint32_t alac_decode(Alac *a, const uint8_t *b, size_t len, float *out) {
    // Where the format puts the middle first, the player's order has it third.
    static const uint8_t places[ALAC_SIDES][ALAC_SIDES] = {{0}, {0, 1}, {2, 0, 1}, {2, 0, 1, 3}, {2, 0, 1, 3, 4}, {2, 0, 1, 4, 5, 3}};
    Bits r = { b, len * 8, 0 };
    uint32_t channel = 0, frames = 0;
    float scale = 1.0f / (float)(1u << (a->bits - 1));
    while (channel < a->channels) {
        uint32_t kind = bits_take(&r, 3);
        if (kind != 0 && kind != 1 && kind != 3) return 0;
        uint32_t sides = kind == 1 ? 2 : 1;
        if (channel + sides > a->channels) return 0;
        r.at += 16;
        uint32_t head = bits_take(&r, 4), cut = (head >> 1 & 3) * 8, n = head & 8 ? bits_take(&r, 32) : a->frames;
        if (r.at > r.bits || !n || n > a->frames || (frames && n != frames) || cut >= a->bits) return 0;
        frames = n;
        uint32_t mix_bits = 0;
        int32_t mix = 0;
        if (head & 1) {
            cut = 0;
            for (uint32_t i = 0; i < n; i++) for (uint32_t s = 0; s < sides; s++) a->side[s][i] = sign_wide(bits_take(&r, a->bits), a->bits);
        } else {
            uint32_t bits = a->bits - cut + sides - 1;
            // Wider than 32 is nothing an encoder makes.
            if (bits > 32) return 0;
            mix_bits = bits_take(&r, 8);
            mix = (int8_t)bits_take(&r, 8);
            if (mix_bits > 31) return 0;
            uint32_t mode[2], shift[2], pb[2], order[2];
            int16_t coef[2][32];
            for (uint32_t s = 0; s < sides; s++) {
                mode[s] = bits_take(&r, 4);
                shift[s] = bits_take(&r, 4);
                pb[s] = bits_take(&r, 3);
                order[s] = bits_take(&r, 5);
                for (uint32_t k = 0; k < order[s]; k++) coef[s][k] = (int16_t)bits_take(&r, 16);
            }
            if (cut) for (uint32_t i = 0; i < n * sides; i++) a->low[i] = (uint16_t)bits_take(&r, cut);
            for (uint32_t s = 0; s < sides; s++) {
                if (r.at > r.bits || !alac_residue(a, &r, a->pred, n, bits, a->pb * pb[s] / 4)) return 0;
                if (mode[s]) alac_predict(a->pred, a->pred, n, NULL, 31, bits, 0);
                alac_predict(a->pred, a->side[s], n, coef[s], order[s], bits, shift[s]);
            }
        }
        if (r.at > r.bits) return 0;
        for (uint32_t i = 0; i < n; i++) {
            int32_t v[2] = { a->side[0][i], sides == 2 ? a->side[1][i] : 0 };
            if (mix) {
                int32_t u = v[0], w = v[1];
                v[0] = (int32_t)((uint32_t)u + (uint32_t)w - (uint32_t)((int32_t)((uint32_t)mix * (uint32_t)w) >> mix_bits));
                v[1] = (int32_t)((uint32_t)v[0] - (uint32_t)w);
            }
            for (uint32_t s = 0; s < sides; s++) {
                if (cut) v[s] = (int32_t)((uint32_t)v[s] << cut | a->low[i * sides + s]);
                uint32_t to = i * a->channels + places[a->channels - 1][channel + s];
                out[to] = (float)v[s] * scale;
                if (a->whole) a->whole[to] = (int32_t)((uint32_t)v[s] << (32 - a->bits));
            }
        }
        channel += sides;
    }
    return frames;
}

// The settings, out of the "alac" box in the box of that name.
static const uint8_t *alac_config(const uint8_t *b, size_t len, size_t *n) {
    size_t all, in, most;
    const uint8_t *moov = box_find(b, len, "moov", &all), *trak;
    for (; moov && (trak = box_find(moov, all, "trak", &in)); all -= (size_t)(trak + in - moov), moov = trak + in) {
        const uint8_t *stsd = box_path(trak, in, (const char *const[]){"mdia", "minf", "stbl", "stsd", NULL}, &most);
        const uint8_t *entry = stsd && most > 8 ? box_find(stsd + 8, most - 8, "alac", &most) : NULL;
        const uint8_t *own = entry && most > 28 ? box_find(entry + 28, most - 28, "alac", &most) : NULL;
        if (own && most >= 28) { *n = most - 4; return own + 4; }
    }
    return NULL;
}
