/*
 * The opening and the ending of a song as Automix's two models hear them: where its beats are, and where somebody sings. The
 * spectrograms are in C from `native/analyzer/mel_spectrogram.cpp` and `vocal_spectrogram.cpp`, the way they go through the
 * models is from `BeatTracker.kt` and `VocalTracker.kt`, all four ported from Orchard (https://github.com/SFG5453/Orchard), and
 * which parts of a song they get is from `TrackAnalyzer.kt`. What is made of the answers is in `core/heard.blood`.
 *
 * Copyright (C) 2026 SFG545 (original Orchard implementation)
 * Copyright (C) 2026 Kushagra Singh (BitChord adaptation)
 *
 * Orchard's original source is licensed under the GNU Affero General Public License, version 3 or
 * later. Per AGPLv3 section 13, this file is combined here into BitChord -- a work licensed under the
 * GNU General Public License, version 3 or later -- and remains itself governed by the AGPLv3.
 */
enum {
    HEAR_RATE = 44100,
    MEL_FFT = 1024, MEL_HOP = 441, MELS = 128, MEL_RATE = HEAR_RATE / 2,
    SING_FFT = 4096, SING_HOP = 1024, SING_BINS = SING_FFT / 2 + 1, SING_FRAMES = 960,
    HEAR_SPAN = (SING_FRAMES - 2) * SING_HOP,  // what one run of the narrower model covers
    HEAR_OVERLAP = HEAR_RATE, HEAR_LEAST = 12 * HEAR_RATE,
    HEAR_HEADS = 2, HEAR_TAILS = 3, HEAR_MOST = 6,
    HEAR_HEAD = 5, HEAR_EACH = 4,
};
enum { HEARD_SOME = 1, HEARD_HEAD = 2, HEARD_TAIL = 4, HEARD_BOTH_MODELS = 8 };

// Torch's `center=True, pad_mode="reflect"`: a frame is around its time, and mirrored at the ends.
static size_t mirrored(int64_t i, size_t n) { return (size_t)(i < 0 ? -i : i >= (int64_t)n ? 2 * ((int64_t)n - 1) - i : i); }
static double hann(size_t i, size_t n) { return 0.5 - 0.5 * cos(2 * STUDY_PI * (double)i / (double)n); }

// Slaney's scale of pitch: straight below 1 kHz and logarithmic above.
static double mel_of(double hz) { return hz >= 1000 ? 15 + log(hz / 1000) / (log(6.4) / 27) : hz * 3 / 200; }
static double hz_of(double mel) { return mel >= 15 ? 1000 * exp(log(6.4) / 27 * (mel - 15)) : mel * 200 / 3; }

static size_t mel_frames(size_t n) { return n / MEL_HOP + 1; }
// `mel_frames(n)` rows of MELS, from `n` samples at MEL_RATE.
static bool mel_read(const float *s, size_t n, float *out) {
    Fft f = {0};
    Complex v[MEL_FFT];
    float window[MEL_FFT];
    double size[MEL_FFT / 2 + 1], edge[MELS + 2];
    if (n <= MEL_FFT / 2 + 1 || !fft_open(&f, MEL_FFT)) { fft_close(&f); return false; }
    for (size_t i = 0; i < MEL_FFT; i++) window[i] = (float)hann(i, MEL_FFT);
    const double low = mel_of(30), high = mel_of(11000), step = (double)MEL_RATE / MEL_FFT;
    for (size_t i = 0; i < MELS + 2; i++) edge[i] = hz_of(low + (high - low) * (double)i / (MELS + 1));
    for (size_t frame = 0; frame < mel_frames(n); frame++) {
        for (size_t i = 0; i < MEL_FFT; i++) v[i] = (Complex){ s[mirrored((int64_t)(frame * MEL_HOP + i) - MEL_FFT / 2, n)] * window[i], 0 };
        fft_run(&f, v);
        for (size_t bin = 0; bin <= MEL_FFT / 2; bin++) size[bin] = sqrt((double)v[bin].re * v[bin].re + (double)v[bin].im * v[bin].im) / 32;
        for (size_t mel = 0; mel < MELS; mel++) {
            const double left = edge[mel], middle = edge[mel + 1], right = edge[mel + 2];
            double sum = 0;
            for (size_t bin = (size_t)(left / step); bin <= MEL_FFT / 2 && (double)bin * step < right; bin++) {
                double hz = (double)bin * step;
                sum += size[bin] * fmax(0, fmin((hz - left) / (middle - left), (right - hz) / (right - middle)));
            }
            out[frame * MELS + mel] = (float)log1p(1000 * fmax(sum, 1e-10));
        }
    }
    fft_close(&f);
    return true;
}

static size_t sing_frames(size_t n) { return n / SING_HOP + 1; }
// How much there is of each bin at each frame, as the model wants it: [channel][bin][frame], with silence behind the end.
static bool sing_read(const int16_t *s, size_t n, float *out) {
    Fft f = {0};
    Complex *v = malloc(SING_FFT * sizeof *v);
    float *window = malloc(SING_FFT * sizeof *window);
    bool ok = v && window && n > SING_FFT / 2 + 1 && sing_frames(n) <= SING_FRAMES && fft_open(&f, SING_FFT);
    if (ok) {
        memset(out, 0, (size_t)2 * SING_BINS * SING_FRAMES * sizeof *out);
        for (size_t i = 0; i < SING_FFT; i++) window[i] = (float)(hann(i, SING_FFT) / 32768);
        for (size_t side = 0; side < 2; side++) for (size_t frame = 0; frame < sing_frames(n); frame++) {
            for (size_t i = 0; i < SING_FFT; i++) v[i] = (Complex){ s[mirrored((int64_t)(frame * SING_HOP + i) - SING_FFT / 2, n) * 2 + side] * window[i], 0 };
            fft_run(&f, v);
            for (size_t bin = 0; bin < SING_BINS; bin++) out[(side * SING_BINS + bin) * SING_FRAMES + frame] = sqrtf(v[bin].re * v[bin].re + v[bin].im * v[bin].im);
        }
    }
    fft_close(&f);
    free(v);
    free(window);
    return ok;
}
// How much of what is between 200 and 4000 Hz is a voice, for each frame.
static void sing_share(const float *mix, const float *voice, size_t frames, double *out) {
    const size_t low = 200 * SING_FFT / HEAR_RATE, high = 4000 * SING_FFT / HEAR_RATE + 1;
    for (size_t frame = 0; frame < frames; frame++) {
        double sum = 0;
        size_t count = 0;
        for (size_t side = 0; side < 2; side++) for (size_t bin = low; bin <= high; bin++) {
            size_t at = (side * SING_BINS + bin) * SING_FRAMES + frame;
            if (mix[at] <= 1e-6f) continue;
            sum += held(voice[at] / mix[at], 0, 1);
            count++;
        }
        out[frame] = count ? sum / (double)count : 0;
    }
}

// Two short filters that change the rate: 48000 to 44100 is 160 to 147, and then to half.
enum { HEAR_UP = 147, HEAR_DOWN = 160, HEAR_TAPS = 48, HALF_TAPS = 128 };
// One step of a filter that lets through what is below `cut` of the rate, `at` samples from its middle.
static double tap(double at, double cut, double half) {
    if (fabs(at) >= half) return 0;
    double x = 2 * STUDY_PI * cut * at, part = STUDY_PI * at / half;
    return (fabs(x) < 1e-9 ? 1 : sin(x) / x) * (0.42 + 0.5 * cos(part) + 0.08 * cos(2 * part));
}

// The part of a song that is heard, at HEAR_RATE and in 16 bits: 11 MB for the 65 seconds of an ending.
typedef struct { int16_t *s; size_t n, room; } Piece;

// Reads on from `next`, which gives stereo at RATE and says how much, 0 at the end, until the piece is full or the song is over.
static bool piece_read(Piece *p, uint32_t (*next)(void *, float *, uint32_t), void *from, const atomic_bool *drop) {
    enum { BLOCK = 4096 };
    float (*taps)[HEAR_TAPS] = malloc(HEAR_UP * sizeof *taps), *in = calloc((BLOCK + HEAR_TAPS) * 2, sizeof *in);
    bool ok = taps && in;
    for (int phase = 0; ok && phase < HEAR_UP; phase++) {
        double sum = 0;
        for (int i = 0; i < HEAR_TAPS; i++) sum += taps[phase][i] = (float)tap(i - (HEAR_TAPS / 2 - 1) - (double)phase / HEAR_UP, 0.45, HEAR_TAPS / 2.0);
        for (int i = 0; i < HEAR_TAPS; i++) taps[phase][i] /= (float)sum;
    }
    // The first sound is in the middle of the filter for the first sample.
    size_t have = HEAR_TAPS / 2 - 1;
    int64_t base = 0;  // the sample of the song, and so many more, that in[0] is
    bool over = false;
    while (ok && p->n < p->room && !atomic_load(drop)) {
        if (over) break;
        size_t got = next(from, in + have * 2, (uint32_t)(BLOCK + HEAR_TAPS - have));
        // What the filter still wants behind the end is silence.
        if (!got) { over = true; got = HEAR_TAPS / 2; memset(in + have * 2, 0, got * 2 * sizeof *in); }
        have += got;
        size_t first = 0;
        while (p->n < p->room) {
            int64_t at = (int64_t)p->n * HEAR_DOWN;
            first = (size_t)(at / HEAR_UP - base);
            if (first + HEAR_TAPS > have) break;
            const float *t = taps[at % HEAR_UP], *x = in + first * 2;
            float left = 0, right = 0;
            for (int i = 0; i < HEAR_TAPS; i++) { left += x[i * 2] * t[i]; right += x[i * 2 + 1] * t[i]; }
            p->s[p->n * 2] = (int16_t)lrintf(fmaxf(-32768, fminf(32767, left * 32768)));
            p->s[p->n * 2 + 1] = (int16_t)lrintf(fmaxf(-32768, fminf(32767, right * 32768)));
            p->n++;
        }
        if (first > have) first = have;
        memmove(in, in + first * 2, (have - first) * 2 * sizeof *in);
        base += (int64_t)first;
        have -= first;
    }
    free(taps);
    free(in);
    return ok && !atomic_load(drop);
}

// Both sides together, at half the rate.
static float *piece_half(const int16_t *s, size_t n, size_t *len) {
    float t[HALF_TAPS + 1], sum = 0, *out = malloc((n / 2 + 1) * sizeof *out);
    for (int i = 0; i <= HALF_TAPS; i++) sum += t[i] = (float)tap(i - HALF_TAPS / 2, 0.25, HALF_TAPS / 2.0);
    for (int i = 0; i <= HALF_TAPS; i++) t[i] /= sum * 65536;
    *len = n / 2;
    for (size_t at = 0; out && at < *len; at++) {
        float x = 0;
        for (int i = 0; i <= HALF_TAPS; i++) {
            int64_t from = (int64_t)at * 2 + i - HALF_TAPS / 2;
            // The first and last sample go on, for silence there would sound like a beat.
            const int16_t *p = s + (from < 0 ? 0 : from >= (int64_t)n ? (int64_t)n - 1 : from) * 2;
            x += (float)(p[0] + p[1]) * t[i];
        }
        out[at] = x;
    }
    return out;
}

typedef struct { size_t from, n; size_t beats, sung; double *beat, *down, *voice; } Heard;

// The windows over `n` samples: as few as cover them and share a second with their neighbours, spread evenly.
static size_t hear_windows(size_t n, Heard *w) {
    if (n < HEAR_RATE) return 0;
    if (n <= HEAR_SPAN + 64) { w[0] = (Heard){ .n = n < HEAR_SPAN ? n : HEAR_SPAN }; return 1; }
    // A few samples too many are no reason for one more.
    size_t count = (n - HEAR_OVERLAP - 64 + HEAR_SPAN - HEAR_OVERLAP - 1) / (HEAR_SPAN - HEAR_OVERLAP);
    if (count > HEAR_MOST) count = HEAR_MOST;
    for (size_t i = 0; i < count; i++) w[i] = (Heard){ .from = (n - HEAR_SPAN) * i / (count - 1), .n = HEAR_SPAN };
    return count;
}

// For tests: beats at so many to the minute, the first of them so many seconds in, and so much voice, without a model.
static struct { bool on; double bpm, first, voice; } hear_pretend;
static void pretend_window(Heard *w, double from) {
    w->beats = mel_frames(w->n / 2);
    w->sung = sing_frames(w->n);
    w->beat = malloc(w->beats * sizeof *w->beat);
    w->down = malloc(w->beats * sizeof *w->down);
    w->voice = malloc(w->sung * sizeof *w->voice);
    if (!w->beat || !w->down || !w->voice) { w->beats = w->sung = 0; return; }
    for (size_t i = 0; i < w->beats; i++) {
        double at = (from + (double)w->from / HEAR_RATE + (double)i / 50 - hear_pretend.first) * hear_pretend.bpm / 60, beat = round(at), off = fabs(at - beat) * 3000 / hear_pretend.bpm;
        w->beat[i] = 5 - 4 * off * off;
        w->down[i] = fmod(beat, 4) == 0 ? w->beat[i] : -9;
    }
    for (size_t i = 0; i < w->sung; i++) w->voice[i] = hear_pretend.voice;
}

static bool hear_beats(void *session, const int16_t *s, Heard *w) {
    static const char *const names[] = {"beat", "downbeat"};
    size_t n;
    float *half = piece_half(s + w->from * 2, w->n, &n), *mels = half ? malloc(mel_frames(n) * MELS * sizeof *mels) : NULL;
    const size_t frames = half ? mel_frames(n) : 0;
    void *out[2] = {0};
    bool ok = mels && mel_read(half, n, mels) && ort_run(session, "input_spectrogram", mels, frames * MELS, (int64_t[]){1, (int64_t)frames, MELS}, 3, names, 2, out);
    const float *beat = ok ? ort_answer(out[0], frames) : NULL, *down = ok ? ort_answer(out[1], frames) : NULL;
    if (beat && down) {
        w->beat = malloc(frames * sizeof *w->beat);
        w->down = malloc(frames * sizeof *w->down);
        if (w->beat && w->down) { w->beats = frames; for (size_t i = 0; i < frames; i++) { w->beat[i] = beat[i]; w->down[i] = down[i]; } }
    }
    if (ort.table) for (int i = 0; i < 2; i++) ort_free(ORT_FREE_VALUE, out[i]);
    free(mels);
    free(half);
    return w->beats > 0;
}
static bool hear_voice(void *session, const int16_t *s, Heard *w, float *mix) {
    static const char *const names[] = {"target_magnitude"};
    const size_t all = (size_t)2 * SING_BINS * SING_FRAMES;
    void *out = NULL;
    bool ok = sing_read(s + w->from * 2, w->n, mix) && ort_run(session, "mix_magnitude", mix, all, (int64_t[]){1, 2, SING_BINS, SING_FRAMES}, 4, names, 1, &out);
    const float *voice = ok ? ort_answer(out, all) : NULL;
    if (voice && (w->voice = malloc(sing_frames(w->n) * sizeof *w->voice))) { w->sung = sing_frames(w->n); sing_share(mix, voice, w->sung, w->voice); }
    if (ort.table) ort_free(ORT_FREE_VALUE, out);
    return w->sung > 0;
}

// Has both models hear a piece that starts `from` seconds into a song of `seconds`. The answer is a list of numbers: what was
// heard, as HEARD_*, where the opening ends and the ending starts, how long the song is, and how many windows there are; and
// for each its start, its length, and how many answers of either kind follow: beats, first beats of a bar, and voice. One model
// is done before the other is loaded, so they are never in memory together. NULL when nothing came of it.
static double *hear_run(const Piece *p, double from, double seconds, int parts, double head_end, double tail_start, const atomic_bool *drop, size_t *len) {
    Heard w[HEAR_MOST] = {0};
    size_t count = hear_windows(p->n, w), beats = 0, voices = 0;
    double *out = NULL;
#ifdef _WIN32
    const int threads = 1;
#else
    // The Kotlin app's "Balanced".
    const int threads = sysconf(_SC_NPROCESSORS_ONLN) >= 4 ? 2 : 1;
#endif
    const bool pretend = hear_pretend.on;
    for (size_t i = 0; pretend && i < count; i++) { pretend_window(&w[i], from); beats += w[i].beats > 0; voices += w[i].sung > 0; }
    void *session = count && !pretend ? ort_load("beat_this_final0_q8.onnx", threads) : NULL;
    for (size_t i = 0; session && i < count && !atomic_load(drop); i++) beats += hear_beats(session, p->s, &w[i]);
    if (session) ort_free(ORT_FREE_SESSION, session);
    session = count && !pretend && !atomic_load(drop) ? ort_load("vocals_umxhq_int8.onnx", threads) : NULL;
    float *mix = session ? malloc((size_t)2 * SING_BINS * SING_FRAMES * sizeof *mix) : NULL;
    for (size_t i = 0; mix && i < count && !atomic_load(drop); i++) voices += hear_voice(session, p->s, &w[i], mix);
    free(mix);
    if (session) ort_free(ORT_FREE_SESSION, session);
    // Neither works here, so there is no use in trying it with the next song.
    if (count && !beats && !voices && !atomic_load(drop)) atomic_store(&ort.gone, 1);
    if ((beats || voices) && !atomic_load(drop)) {
        *len = HEAR_HEAD;
        for (size_t i = 0; i < count; i++) *len += HEAR_EACH + w[i].beats * 2 + w[i].sung;
        out = malloc(*len * sizeof *out);
    }
    if (out) {
        double *at = out;
        *at++ = parts | (beats == count && voices == count ? HEARD_BOTH_MODELS : 0);
        *at++ = head_end;
        *at++ = tail_start;
        *at++ = seconds;
        *at++ = (double)count;
        for (size_t i = 0; i < count; i++) {
            *at++ = from + (double)w[i].from / HEAR_RATE;
            *at++ = (double)w[i].n / HEAR_RATE;
            *at++ = (double)w[i].beats;
            *at++ = (double)w[i].sung;
            for (size_t j = 0; j < w[i].beats; j++) *at++ = w[i].beat[j];
            for (size_t j = 0; j < w[i].beats; j++) *at++ = w[i].down[j];
            for (size_t j = 0; j < w[i].sung; j++) *at++ = w[i].voice[j];
        }
    }
    for (size_t i = 0; i < count; i++) { free(w[i].beat); free(w[i].down); free(w[i].voice); }
#ifdef __GLIBC__
    malloc_trim(0);
#endif
    return out;
}
