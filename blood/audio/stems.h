// Karaoke, where it is heard: the voice, the drums, the bass and the rest of a song, each as loud as its slider says. How much
// of every bit of the sound belongs to which of them comes from `sing.h`, a piece of the song at a time; from
// `StemCut.kt` and `TrackMasks.kt`. Everything here is under `g.lock`.
enum { CUT_FFT = 4096, CUT_HOP = 1024, CUT_BINS = CUT_FFT / 2 + 1, SHARES = 4 };
enum { DRUMS, BASS, OTHERS, VOCALS, STEMS };  // as the model has them
#define SHARE_RATE 44100.0

// What one run of a model said: for each frame, side and part so many bins, from 0 for none of it to 255. With one part it is
// the voice.
typedef struct { int64_t index; uint32_t frames, parts; uint8_t *share; } Share;
typedef struct {
    Share kept[SHARES];
    bool stems, failed, over;   // `over`: nobody wants it, and who works on it frees it
    int users;
    int64_t last;               // the last piece there is, once that is known
    double wanted, took, retry; // where the song is; how long a piece took; not before then
    char *name;                 // what it is read from
    ma_decoder *decoder;
    Packed *packed;
    Stream *stream;
} Masks;

// Pieces are so far apart, and each is a little longer: its edges are the least to be trusted.
#define SHARE_EDGE 0.25
static double share_step(bool stems) { return stems ? 7.3 : 21.6; }
static int64_t share_index(double seconds, double step) {
    int64_t k = (int64_t)floor(seconds / step);
    if (k < 0) return 0;
    return k > 0 && seconds - (double)k * step < SHARE_EDGE ? k - 1 : k;
}
static const Share *share_find(const Masks *m, int64_t index) {
    for (int i = 0; i < SHARES; i++) if (m->kept[i].share && m->kept[i].index == index) return &m->kept[i];
    return NULL;
}
// The frame that is around that time, or NULL.
static const uint8_t *share_at(const Masks *m, double seconds, uint32_t *parts) {
    const double step = share_step(m->stems);
    int64_t k = share_index(seconds, step);
    const uint8_t *end = NULL;
    for (int64_t i = k; i <= k + 1; i++) {
        const Share *s = share_find(m, i);
        double in = seconds - (double)i * step;
        if (!s || in < 0) continue;
        uint32_t frame = (uint32_t)(in * SHARE_RATE / CUT_HOP + 0.5);
        *parts = s->parts;
        // The last of a song rings on a little behind its end.
        if (frame >= s->frames && frame < s->frames + 4) end = s->share + (size_t)(s->frames - 1) * 2 * s->parts * CUT_BINS;
        if (frame < s->frames) return s->share + (size_t)frame * 2 * s->parts * CUT_BINS;
    }
    return end;
}

typedef struct {
    float past[CUT_FFT * 2], sum[CUT_FFT * 2], ready[CUT_HOP * 2], tail[CUT_FFT * 2], applied[STEMS];
    uint32_t filled, warm, cutting, tail_at, tail_n;
    uint64_t pos, owed;   // the song's next sample to go in; and how many went in and aren't out yet
    bool on, over, leaving, fresh;  // `fresh`: nothing has been read since it began
    Masks *masks;
} Cut;
static Cut cuts[2];  // one for each deck
static struct {
    bool on, plain;      // `plain`: the models aren't there, and `voice.h` does what it can
    float level[STEMS];
    Fft fft;
    float window[CUT_FFT];
    uint32_t bin[CUT_BINS];  // the model's, for each at RATE
    bool ready;
} sing;

static bool cut_ready(void) {
    if (sing.ready) return true;
    if (!fft_open(&sing.fft, CUT_FFT)) { fft_close(&sing.fft); sing.fft = (Fft){0}; return false; }
    for (int i = 0; i < CUT_FFT; i++) sing.window[i] = (float)(0.5 - 0.5 * cos(2 * STUDY_PI * i / CUT_FFT));
    for (int i = 0; i < CUT_BINS; i++) {
        uint32_t at = (uint32_t)(i * RATE / SHARE_RATE + 0.5);
        sing.bin[i] = at < CUT_BINS ? at : CUT_BINS - 1;
    }
    return sing.ready = true;
}

// Begins anew, with the song about to go on at `at`.
static void cut_reset(Cut *c, uint64_t at) {
    memset(c->past, 0, sizeof c->past);
    memset(c->sum, 0, sizeof c->sum);
    memset(c->ready, 0, sizeof c->ready);
    c->filled = c->warm = c->cutting = c->tail_at = c->tail_n = 0;
    c->owed = 0;
    c->pos = at;
    c->on = c->over = c->leaving = false;
    c->fresh = true;
    memcpy(c->applied, sing.level, sizeof c->applied);
    if (c->masks) c->masks->wanted = (double)at / RATE;
}

static void cut_frame(Cut *c) {
    bool same = true;
    for (int i = 0; i < STEMS; i++) {
        float step = sing.level[i] - c->applied[i];
        c->applied[i] = fabsf(step) < 0.01f ? sing.level[i] : c->applied[i] + step * 0.5f;
        if (c->applied[i] != 1) same = false;
    }
    const double at = ((double)c->pos - CUT_FFT / 2) / RATE;
    if (c->masks) c->masks->wanted = at < 0 ? 0 : at;
    uint32_t parts = 0;
    const uint8_t *share = !same && !c->leaving && c->masks && at >= 0 ? share_at(c->masks, at, &parts) : NULL;
    if (share) {
        // Both sides in one transform, left as the real part and right as the imaginary one.
        static Complex v[CUT_FFT];
        static float keep[2][CUT_BINS];
        for (int side = 0; side < 2; side++) for (int k = 0; k < CUT_BINS; k++) {
            const uint8_t *p = share + (size_t)side * parts * CUT_BINS + sing.bin[k];
            if (parts == 1) { keep[side][k] = 1 + (c->applied[VOCALS] - 1) * p[0] / 255.0f; continue; }
            float kept = 0, all = 0;
            for (int i = 0; i < STEMS; i++) { float x = p[i * CUT_BINS]; kept += c->applied[i] * x; all += x; }
            keep[side][k] = all > 0 ? kept / all : 1;
        }
        for (int i = 0; i < CUT_FFT; i++) v[i] = (Complex){ c->past[i * 2] * sing.window[i], c->past[i * 2 + 1] * sing.window[i] };
        fft_run(&sing.fft, v);
        for (int k = 0; k < CUT_BINS; k++) {
            int j = (CUT_FFT - k) % CUT_FFT;
            Complex a = v[k], b = v[j];
            float x = (keep[0][k] + keep[1][k]) / 2, y = (keep[0][k] - keep[1][k]) / 2;
            v[k] = (Complex){ a.re * x + b.re * y, a.im * x - b.im * y };
            v[j] = (Complex){ b.re * x + a.re * y, b.im * x - a.im * y };
        }
        // Back again is the same way with the parts swapped.
        for (int i = 0; i < CUT_FFT; i++) v[i] = (Complex){ v[i].im, v[i].re };
        fft_run(&sing.fft, v);
        for (int i = 0; i < CUT_FFT; i++) {
            float w = sing.window[i] / (1.5f * CUT_FFT);
            c->sum[i * 2] += v[i].im * w;
            c->sum[i * 2 + 1] += v[i].re * w;
        }
        c->cutting = CUT_FFT / CUT_HOP;
    } else for (int i = 0; i < CUT_FFT; i++) {
        float w = sing.window[i] * sing.window[i] / 1.5f;
        c->sum[i * 2] += c->past[i * 2] * w;
        c->sum[i * 2 + 1] += c->past[i * 2 + 1] * w;
    }
    // Four windows add up to one. Where all four left the song alone it goes out as it came in, to the bit.
    memcpy(c->ready, c->cutting ? c->sum : c->past, sizeof c->ready);
    if (c->cutting) c->cutting--;
    memmove(c->sum, c->sum + CUT_HOP * 2, (CUT_FFT - CUT_HOP) * 2 * sizeof(float));
    memset(c->sum + (CUT_FFT - CUT_HOP) * 2, 0, CUT_HOP * 2 * sizeof(float));
    memmove(c->past, c->past + CUT_HOP * 2, (CUT_FFT - CUT_HOP) * 2 * sizeof(float));
}

// `n` frames in, and those from CUT_FFT before out: how many, for the first ones only fill it.
static uint32_t cut_run(Cut *c, const float *in, uint32_t n, float *out) {
    uint32_t done = 0;
    for (uint32_t i = 0; i < n; i++) {
        float *to = &c->past[(CUT_FFT - CUT_HOP + c->filled) * 2], *from = &c->ready[c->filled * 2];
        to[0] = in[i * 2];
        to[1] = in[i * 2 + 1];
        if (c->warm < CUT_FFT) c->warm++;
        else if (c->owed) { out[done * 2] = from[0]; out[done * 2 + 1] = from[1]; done++; c->owed--; }
        c->pos++;
        if (++c->filled == CUT_HOP) { c->filled = 0; cut_frame(c); }
    }
    return done;
}

// Once nothing in it is changed any more, what it holds becomes the tail, and the song goes past it again.
static bool cut_leave(Cut *c) {
    if (!c->leaving || c->cutting) return false;
    uint32_t junk = CUT_FFT - c->warm, first = CUT_HOP - c->filled;
    memcpy(c->tail, c->ready + c->filled * 2, first * 2 * sizeof(float));
    memcpy(c->tail + first * 2, c->past, (CUT_FFT - first) * 2 * sizeof(float));
    c->tail_at = junk;
    c->tail_n = junk + (uint32_t)(c->owed < c->warm ? c->owed : c->warm);
    c->on = c->leaving = false;
    // After the song's end only silence went in.
    return true;
}
static uint32_t cut_tail(Cut *c, float *out, uint32_t n) {
    uint32_t some = c->tail_n - c->tail_at < n ? c->tail_n - c->tail_at : n;
    memcpy(out, c->tail + c->tail_at * 2, some * 2 * sizeof(float));
    c->tail_at += some;
    return some;
}
// Karaoke goes on and off while songs play. `live` is for a broadcast, which nothing here can hear ahead of time.
static void cut_tend(Cut *c, bool live) {
    if (!sing.on || sing.plain || live) { c->leaving = c->on; return; }
    c->leaving = false;
    // What the last time left is heard first.
    if (c->on || c->tail_at < c->tail_n) return;
    const bool fresh = c->fresh;
    cut_reset(c, c->pos);
    c->on = true;
    // In the middle of a song it comes in from the song as it is.
    if (!fresh) for (int i = 0; i < STEMS; i++) c->applied[i] = 1;
}
