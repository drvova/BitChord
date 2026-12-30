// How much there is of each pitch in what is heard now, for the graph of the equalizer. Part of player.c.

enum { TAP = 4096 };
static struct {
    bool on;
    uint32_t at;
    float in[TAP];  // the last of what was heard, both sides as one, before the volume
} pitches;

static void pitches_put(float x) { pitches.in[pitches.at] = x; pitches.at = (pitches.at + 1) % TAP; }

// In place, over TAP values.
static void pitches_turn(float *re, float *im) {
    for (uint32_t i = 1, j = 0; i < TAP; i++) {
        uint32_t bit = TAP >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { float r = re[i], m = im[i]; re[i] = re[j]; im[i] = im[j]; re[j] = r; im[j] = m; }
    }
    for (uint32_t len = 2; len <= TAP; len <<= 1) {
        double a = -2 * 3.14159265358979 / len;
        for (uint32_t k = 0; k < len / 2; k++) {
            float c = (float)cos(a * k), s = (float)sin(a * k);
            for (uint32_t i = k; i < TAP; i += len) {
                uint32_t o = i + len / 2;
                float r = re[o] * c - im[o] * s, m = re[o] * s + im[o] * c;
                re[o] = re[i] - r; im[o] = im[i] - m;
                re[i] += r; im[i] += m;
            }
        }
    }
}

// Power up to `hz`, straight between two steps, so that a band narrower than one gets its share.
static double pitches_up_to(const double *sum, double hz) {
    double at = hz * TAP / RATE + 0.5;
    if (at >= TAP / 2) return sum[TAP / 2];
    uint32_t i = (uint32_t)at;
    return sum[i] + (sum[i + 1] - sum[i]) * (at - i);
}

// `n` bands from 20 Hz to 20 kHz, each as wide to the ear, in decibels under a full tone. Listens from the first call with
// `on` until one without. False while there is nothing to tell.
bool bc_audio_bands(bool on, float *out, size_t n) {
    static float in[TAP], re[TAP], im[TAP];
    static double sum[TAP / 2 + 1];
    if (!g.ready) return false;
    ma_mutex_lock(&g.lock);
    bool was = pitches.on, plays = g.playing && exact.mode == USUAL;
    if (on != was) memset(&pitches, 0, sizeof pitches);
    pitches.on = on;
    if (on && was) for (uint32_t i = 0; i < TAP; i++) in[i] = pitches.in[(pitches.at + i) % TAP];
    ma_mutex_unlock(&g.lock);
    if (!on || !was || !plays) return false;
    for (uint32_t i = 0; i < TAP; i++) {
        re[i] = in[i] * (0.5f - 0.5f * cosf(2 * 3.14159265f * i / TAP));
        im[i] = 0;
    }
    pitches_turn(re, im);
    // A full tone is 1: its half of the power, and 3/8 of that is what the window leaves.
    double whole = 0.25 * 0.375 * (double)TAP * TAP;
    sum[0] = 0;
    for (uint32_t i = 0; i < TAP / 2; i++) sum[i + 1] = sum[i] + (i ? ((double)re[i] * re[i] + (double)im[i] * im[i]) / whole : 0);
    for (size_t i = 0; i < n; i++) {
        double low = 20 * pow(1000, (double)i / n), high = 20 * pow(1000, (double)(i + 1) / n);
        out[i] = (float)(10 * log10(fmax(pitches_up_to(sum, high) - pitches_up_to(sum, low), 1e-12)));
    }
    return true;
}
