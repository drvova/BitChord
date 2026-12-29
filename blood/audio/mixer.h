// What a deck goes through while two songs are mixed: DJ filters, a three-band equalizer and an echo,
// as in `TransitionFilterProcessor.kt`, and a change of tempo that leaves the pitch alone.
enum { LANES = 7, STEP = 64 };
enum { GAIN, LOW, MID, HIGH, HP, LP, ECHO };  // `bitchord.mix.Lane`, in the same order

// Second-order sections, two to a filter: a 24 dB Butterworth.
typedef struct { float a1, a2, a3, k, s[2][2]; } Svf;
static void svf_set(Svf *f, double hz, float q) {
    float g = tanf((float)(3.14159265358979 * hz / RATE)), k = 1 / q;
    f->a1 = 1 / (1 + g * (g + k));
    f->a2 = g * f->a1;
    f->a3 = g * f->a2;
    f->k = k;
}
static float svf_run(Svf *f, int c, float x, bool high) {
    float *s = f->s[c], v3 = x - s[1], v1 = f->a1 * s[0] + f->a2 * v3, v2 = s[1] + f->a2 * s[0] + f->a3 * v3;
    s[0] = 2 * v1 - s[0];
    s[1] = 2 * v2 - s[1];
    return high ? x - f->k * v1 - v2 : v2;
}

typedef struct { float b0, b1, b2, a1, a2, s[2][2]; } Band;
static void band_set(Band *b, int lane, double db) {
    static const double hz[] = { 0, 250, 1000, 4000 };
    double a = pow(10, db / 40), w = 2 * 3.14159265358979 * hz[lane] / RATE, c = cos(w), n0, n1, n2, d0, d1, d2;
    if (lane == MID) {
        double t = sin(w) / (2 * 0.6);
        n0 = 1 + t * a; n1 = -2 * c; n2 = 1 - t * a;
        d0 = 1 + t / a; d1 = -2 * c; d2 = 1 - t / a;
    } else {
        double k = 2 * sqrt(a) * sin(w) / 2 * sqrt(2), up = lane == LOW ? 1 : -1;
        n0 = a * ((a + 1) - up * (a - 1) * c + k);
        n1 = up * 2 * a * ((a - 1) - up * (a + 1) * c);
        n2 = a * ((a + 1) - up * (a - 1) * c - k);
        d0 = (a + 1) + up * (a - 1) * c + k;
        d1 = up * -2 * ((a - 1) + up * (a + 1) * c);
        d2 = (a + 1) + up * (a - 1) * c - k;
    }
    b->b0 = (float)(n0 / d0); b->b1 = (float)(n1 / d0); b->b2 = (float)(n2 / d0);
    b->a1 = (float)(d1 / d0); b->a2 = (float)(d2 / d0);
}
static float band_run(Band *b, int c, float x) {
    float *s = b->s[c], y = b->b0 * x + s[0];
    s[0] = b->b1 * x - b->a1 * y + s[1];
    s[1] = b->b2 * x - b->a2 * y;
    return y;
}

// One side of a mix.
typedef struct {
    float lanes[LANES][CURVE];
    Svf low_pass[2], high_pass[2];
    Band bands[3];
} Side;

static float curve_at(const float *c, double x) {
    if (x <= 0) return c[0];
    if (x >= 1) return c[CURVE - 1];
    double p = x * (CURVE - 1);
    int i = (int)p;
    return c[i] + (c[i + 1] - c[i]) * (float)(p - i);
}

// Filters and equalizes `n` frames, no more than STEP, at `x` of the way through the mix.
static void side_run(Side *s, float *b, uint32_t n, double x) {
    static const float q[] = { 0.54120f, 1.30656f };
    // A cutoff at an end of the range is no filter.
    float lp = curve_at(s->lanes[LP], x), hp = curve_at(s->lanes[HP], x);
    if (lp < 19900) {
        for (int i = 0; i < 2; i++) svf_set(&s->low_pass[i], lp, q[i]);
        for (uint32_t i = 0; i < n * 2; i++) for (int j = 0; j < 2; j++) b[i] = svf_run(&s->low_pass[j], i & 1, b[i], false);
    }
    if (hp > 20.5f) {
        for (int i = 0; i < 2; i++) svf_set(&s->high_pass[i], hp, q[i]);
        for (uint32_t i = 0; i < n * 2; i++) for (int j = 0; j < 2; j++) b[i] = svf_run(&s->high_pass[j], i & 1, b[i], true);
    }
    for (int lane = LOW; lane <= HIGH; lane++) {
        float db = curve_at(s->lanes[lane], x);
        Band *band = &s->bands[lane - LOW];
        if (fabsf(db) < 0.01f) { memset(band->s, 0, sizeof band->s); continue; }
        band_set(band, lane, db);
        for (uint32_t i = 0; i < n * 2; i++) b[i] = band_run(band, i & 1, b[i]);
    }
}

// The last beats of a song, again and again, each darker, thinner and softer than the one before.
enum { ECHO_REPEATS = 8 };
static struct { float ring[RATE * 2], low[2], high[2]; uint32_t delay, at; uint64_t left; } echo;
static void echo_start(uint32_t delay) {
    echo.delay = delay > RATE ? RATE : delay;
    memset(echo.ring, 0, echo.delay * 2 * sizeof(float));
    memset(echo.low, 0, sizeof echo.low);
    memset(echo.high, 0, sizeof echo.high);
    echo.at = 0;
    echo.left = 0;
}
// Takes in one sample and gives back what the echo adds.
static float echo_run(int c, float in) {
    const float dark = 0.367547f, thin = 0.032195f;  // one pole at 3500 Hz, and one at 250
    float *cell = &echo.ring[echo.at * 2 + (uint32_t)c], was = *cell;
    echo.low[c] += dark * (was - echo.low[c]);
    echo.high[c] += thin * (echo.low[c] - echo.high[c]);
    *cell = in + (echo.low[c] - echo.high[c]) * 0.4f;
    return was * 0.5f;
}
static void echo_step(void) { if (++echo.at >= echo.delay) echo.at = 0; }

// Another tempo at the same pitch: the song is cut in pieces of 50 ms, which are laid out closer or
// further apart. Each may move by 10 ms to where it goes on best from the one before (WSOLA).
enum { LAY = 2400, SEAM = 576, SLACK = 480, STRETCH_CAP = 8192 };
typedef struct {
    double rate;       // 1 is off
    double ease, beat, until;  // how much closer to 1 it gets each beat, a beat's frames, and where the next is
    float in[STRETCH_CAP * 2], tail[SEAM * 2], out[LAY * 2];
    uint32_t have, out_at, out_len;
    uint64_t base;     // the song's frame that `in` starts with
    double at;         // the song's frame that is heard next
    double next;       // where the next piece should start, in the song
    uint64_t went;     // where the last one would go on
    bool running;      // there is a last one
    bool leaving;      // back at 1: the rest of `in` is played as it is
} Stretch;

static void stretch_start(Stretch *s, double rate, uint64_t at) {
    s->rate = rate;
    s->ease = 0;
    s->have = s->out_at = s->out_len = 0;
    s->base = s->went = at;
    s->at = s->next = (double)at;
    s->running = s->leaving = false;
}
static bool stretching(const Stretch *s) { return s->rate != 1 || s->running || s->leaving; }

static void stretch_forget(Stretch *s, uint64_t before) {
    if (before <= s->base) return;
    uint32_t n = before - s->base < s->have ? (uint32_t)(before - s->base) : s->have;
    memmove(s->in, s->in + n * 2, (s->have - n) * 2 * sizeof(float));
    s->have -= n;
    s->base += n;
}
// How well the song goes on from the last piece at `from`.
static float seam_fit(const float *tail, const float *from, uint32_t skip) {
    float cross = 0, power = 1e-6f;
    for (uint32_t i = 0; i < SEAM * 2; i += skip * 2) {
        float a = tail[i] + tail[i + 1], b = from[i] + from[i + 1];
        cross += a * b;
        power += b * b;
    }
    return cross / sqrtf(power);
}
// How many more frames of the song it needs in `in` before the next piece.
static uint32_t stretch_needs(const Stretch *s) {
    uint64_t end = (uint64_t)s->next + 1 + SLACK + LAY + SEAM;
    return end > s->base + s->have ? (uint32_t)(end - s->base - s->have) : 0;
}
static void stretch_piece(Stretch *s) {
    uint64_t middle = (uint64_t)(s->next + 0.5), best = middle;
    if (s->running && s->rate == 1) best = s->went;
    else if (s->running) {
        uint64_t from = middle > s->base + SLACK ? middle - SLACK : s->base, to = middle + SLACK;
        float top = -1e30f;
        for (uint64_t at = from; at <= to; at += 6) {
            float fit = seam_fit(s->tail, s->in + (at - s->base) * 2, 4);
            if (fit > top) { top = fit; best = at; }
        }
        uint64_t near = best;
        top = -1e30f;
        for (uint64_t at = near > from + 6 ? near - 6 : from; at <= near + 6 && at <= to; at++) {
            float fit = seam_fit(s->tail, s->in + (at - s->base) * 2, 1);
            if (fit > top) { top = fit; best = at; }
        }
    }
    const float *p = s->in + (best - s->base) * 2;
    if (s->running && s->rate == 1) {
        // This is where the last piece ended, so from here on the song can be played as it is.
        s->running = false;
        s->leaving = true;
        stretch_forget(s, best);
        return;
    }
    memcpy(s->out, p, sizeof s->out);
    if (s->running) for (uint32_t i = 0; i < SEAM; i++) {
        float x = (float)i / SEAM;
        for (int c = 0; c < 2; c++) s->out[i * 2 + (uint32_t)c] = s->tail[i * 2 + (uint32_t)c] * (1 - x) + p[i * 2 + (uint32_t)c] * x;
    }
    memcpy(s->tail, p + LAY * 2, sizeof s->tail);
    s->running = true;
    s->went = best + LAY;
    s->next += LAY * s->rate;
    s->out_at = 0;
    s->out_len = LAY;
    // One small step of tempo a beat, which nobody hears.
    if (s->ease != 0 && s->next >= s->until) {
        s->until = s->next + s->beat;
        s->rate -= s->ease;
        if (fabs(s->rate - 1) < fabs(s->ease) * 0.5) { s->rate = 1; s->ease = 0; }
    }
    uint64_t keep = s->went < (uint64_t)s->next ? s->went : (uint64_t)s->next;
    stretch_forget(s, keep > SLACK ? keep - SLACK : 0);
}
// Back to the song's own tempo from here on.
static void stretch_ease(Stretch *s, double beat) {
    if (!stretching(s) || s->rate == 1) return;
    double steps = ceil(fabs(s->rate - 1) / 0.0075);
    s->beat = beat > 0 ? beat * RATE : RATE / 2;
    s->ease = (s->rate - 1) / steps;
    s->until = s->next + s->beat;
}
