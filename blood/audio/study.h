/*
 * What Automix knows about a song: its beat, key, energy, and where its sound, intro and outro begin
 * and end. All of it is measured, with no model. In C from `native/analyzer/audio_analysis.cpp` and
 * `tempo_analysis.cpp`, which are ported from Orchard (https://github.com/SFG5453/Orchard).
 *
 * Copyright (C) 2026 SFG545 (original Orchard implementation)
 * Copyright (C) 2026 Kushagra Singh (BitChord adaptation)
 *
 * Orchard's original source is licensed under the GNU Affero General Public License, version 3 or
 * later. Per AGPLv3 section 13, this file is combined here into BitChord -- a work licensed under the
 * GNU General Public License, version 3 or later -- and remains itself governed by the AGPLv3.
 */
enum { STUDY_RATE = 12000, STUDY_MOST = 1200, STUDY_LEVELS = 20, STUDY_HEAD = 20 };
#define STUDY_PI 3.14159265358979323846

typedef struct { float re, im; } Complex;
typedef struct { size_t n; Complex *turns; uint32_t *order; } Fft;

static bool fft_open(Fft *f, size_t n) {
    f->n = n;
    f->turns = malloc(n / 2 * sizeof *f->turns);
    f->order = malloc(n * sizeof *f->order);
    if (!f->turns || !f->order) return false;
    for (size_t i = 0; i < n / 2; i++) {
        double a = -2 * STUDY_PI * (double)i / (double)n;
        f->turns[i] = (Complex){ (float)cos(a), (float)sin(a) };
    }
    f->order[0] = 0;
    for (size_t i = 1; i < n; i++) f->order[i] = (uint32_t)(f->order[i >> 1] >> 1 | (i & 1 ? n >> 1 : 0));
    return true;
}
static void fft_close(Fft *f) { free(f->turns); free(f->order); }
static void fft_run(const Fft *f, Complex *v) {
    for (size_t i = 0; i < f->n; i++) if (i < f->order[i]) { Complex t = v[i]; v[i] = v[f->order[i]]; v[f->order[i]] = t; }
    for (size_t len = 2; len <= f->n; len <<= 1) for (size_t from = 0; from < f->n; from += len) for (size_t k = 0; k < len / 2; k++) {
        Complex w = f->turns[k * (f->n / len)], a = v[from + k], b = v[from + k + len / 2];
        Complex c = { b.re * w.re - b.im * w.im, b.re * w.im + b.im * w.re };
        v[from + k] = (Complex){ a.re + c.re, a.im + c.im };
        v[from + k + len / 2] = (Complex){ a.re - c.re, a.im - c.im };
    }
}

static double held(double x, double lo, double hi) { return x < lo ? lo : x > hi ? hi : x; }
static int by_size(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static double percentile(const double *v, size_t n, double part) {
    double *copy = n ? malloc(n * sizeof *copy) : NULL;
    if (!copy) return 0;
    memcpy(copy, v, n * sizeof *copy);
    qsort(copy, n, sizeof *copy, by_size);
    double x = copy[(size_t)(part * (double)(n - 1))];
    free(copy);
    return x;
}
static double average(const double *v, size_t n, size_t from, size_t to) {
    if (to > n) to = n;
    if (from >= to) return 0;
    double sum = 0;
    for (size_t i = from; i < to; i++) sum += v[i];
    return sum / (double)(to - from);
}

typedef struct {
    double seconds, bpm, beat, first_beat, confidence;
    int key;  // C major is 0, C minor 1, C sharp major 2 and so on; -1 for none
    double key_confidence, start, intro_end, outro_start, end;
    struct { double bpm, downbeat, confidence; } head, tail;
} Study;

// The loudness of each quarter of a second, and what counts as sound in this song.
typedef struct { double *levels; size_t n; double reference, threshold, start, end; } Envelope;
#define ENVELOPE_STEP 0.25

static bool envelope_read(Envelope *e, const float *s, size_t n, double seconds) {
    const size_t window = STUDY_RATE / 4, sustain = 6;
    e->n = (n + window - 1) / window;
    e->levels = calloc(e->n + 1, sizeof *e->levels);
    if (!e->levels) return false;
    for (size_t w = 0; w < e->n; w++) {
        size_t from = w * window, to = from + window < n ? from + window : n;
        double sum = 0;
        for (size_t i = from; i < to; i++) sum += (double)s[i] * s[i];
        e->levels[w] = sqrt(sum / (double)(to - from));
    }
    double floor = percentile(e->levels, e->n, 0.05);
    e->reference = percentile(e->levels, e->n, 0.85);
    e->threshold = fmax(fmax(0.0025, fmin(floor * 2.6, e->reference * 0.28)), e->reference * 0.1);
    e->start = 0;
    for (size_t i = 0; i + sustain <= e->n; i++) {
        size_t active = 0;
        double peak = 0;
        for (size_t j = i; j < i + sustain; j++) { active += e->levels[j] >= e->threshold; peak = fmax(peak, e->levels[j]); }
        if (active < sustain * 2 / 3 || peak < e->threshold * 1.45) continue;
        e->start = fmax(0, (double)i * ENVELOPE_STEP - 0.1);
        break;
    }
    e->end = seconds;
    double silence = fmax(0.0015, fmin(e->threshold * 0.25, e->reference * 0.04));
    size_t quiet = e->n;
    while (quiet && e->levels[quiet - 1] < silence) quiet--;
    if (seconds - (double)quiet * ENVELOPE_STEP >= 0.35) e->end = (double)quiet * ENVELOPE_STEP;
    else for (size_t to = e->n; to > sustain; to--) {
        size_t active = 0;
        for (size_t j = to - sustain; j < to; j++) active += e->levels[j] >= e->threshold;
        if (active >= sustain / 2 && average(e->levels, e->n, to - sustain, to) >= e->threshold * 0.85) {
            e->end = fmin(seconds, (double)to * ENVELOPE_STEP);
            break;
        }
    }
    return true;
}

// Beats. An onset envelope of the whole song and one of its bass alone; the tempo from how the first
// three minutes repeat; and then a loop that follows the beats through the song.
enum { ONSET_FRAME = 512, ONSET_HOP = 128 };
#define ONSET_RATE ((double)STUDY_RATE / ONSET_HOP)

static bool onsets_even(float *v, size_t n) {
    const size_t radius = (size_t)(ONSET_RATE * 0.35);
    double *sums = malloc((n + 1) * sizeof *sums);
    if (!sums) return false;
    sums[0] = 0;
    for (size_t i = 0; i < n; i++) sums[i + 1] = sums[i] + v[i];
    float peak = 0;
    for (size_t i = 0; i < n; i++) {
        size_t from = i > radius ? i - radius : 0, to = i + radius + 1 < n ? i + radius + 1 : n;
        v[i] = (float)fmax(0, v[i] - (sums[to] - sums[from]) / (double)(to - from) * 1.08);
        peak = fmaxf(peak, v[i]);
    }
    if (peak > 0) for (size_t i = 0; i < n; i++) v[i] = sqrtf(v[i] / peak);
    free(sums);
    return true;
}

static bool onsets_read(const float *s, size_t frames, float *full, float *low) {
    Fft f = {0};
    float window[ONSET_FRAME], before[ONSET_FRAME / 2] = {0};
    Complex v[ONSET_FRAME];
    const size_t bass = 150 * ONSET_FRAME / STUDY_RATE;
    bool ok = fft_open(&f, ONSET_FRAME);
    for (size_t i = 0; i < ONSET_FRAME; i++) window[i] = (float)(0.5 - 0.5 * cos(2 * STUDY_PI * (double)i / (ONSET_FRAME - 1)));
    for (size_t at = 0; ok && at < frames; at++) {
        for (size_t i = 0; i < ONSET_FRAME; i++) v[i] = (Complex){ s[at * ONSET_HOP + i] * window[i], 0 };
        fft_run(&f, v);
        float flux = 0, thump = 0;
        for (size_t bin = 1; bin < ONSET_FRAME / 2; bin++) {
            float size = log1pf(sqrtf(v[bin].re * v[bin].re + v[bin].im * v[bin].im)), rise = fmaxf(0, size - before[bin]);
            flux += rise;
            if (bin < bass) thump += rise;
            before[bin] = size;
        }
        full[at] = flux;
        low[at] = thump;
    }
    fft_close(&f);
    return ok && onsets_even(full, frames) && onsets_even(low, frames);
}

static double repeats(const float *v, size_t n, size_t lag) {
    if (!lag || lag >= n) return 0;
    double cross = 0, left = 0, right = 0;
    for (size_t i = lag; i < n; i++) { double a = v[i], b = v[i - lag]; cross += a * b; left += a * a; right += b * b; }
    return cross / sqrt(fmax(1e-12, left * right));
}
static double onset_at(const float *v, size_t n, double at) {
    if (at < 0 || at >= (double)n - 1) return 0;
    size_t i = (size_t)at;
    double part = at - (double)i;
    return v[i] * (1 - part) + v[i + 1] * part;
}
// How far off the middle of three points their peak is.
static double peak_shift(double left, double middle, double right) {
    double bend = left - 2 * middle + right;
    return fabs(bend) > 1e-9 ? held(0.5 * (left - right) / bend, -0.5, 0.5) : 0;
}
static int best_phase(const float *v, size_t n, double lag, double *score) {
    int phases = (int)fmax(1, round(lag)), best = 0;
    *score = -1;
    for (int phase = 0; phase < phases; phase++) {
        double sum = 0;
        size_t count = 0;
        for (double at = phase; at < (double)n; at += lag, count++) sum += onset_at(v, n, at);
        sum /= (double)(count ? count : 1);
        if (sum > *score) { *score = sum; best = phase; }
    }
    return best;
}
static double first_beat(int phase, double lag, double start) {
    double each = lag / ONSET_RATE, first = phase / ONSET_RATE;
    while (first + each < start - 0.15) first += each;
    while (first > start + each) first -= each;
    return fmax(0, first);
}

// Follows the beat from `first`, in frames. Each beat is looked for near where the last ones put it;
// a miss moves the next a little, and the pace very little. Puts the middle pace in `pace`.
static size_t follow_beats(const float *v, size_t n, double first, double lag, double last, double *beats, size_t most, double *pace) {
    const double reach = lag * 0.25;
    double *paces = malloc(most * sizeof *paces), at = first, each = lag;
    size_t count = 0, n_paces = 0;
    while (count < most && at <= last + 1e-6) {
        beats[count++] = fmax(0, at);
        double next = at + each;
        at = next;
        if (next + reach >= (double)n - 1) continue;
        int from = (int)floor(next - reach), to = (int)ceil(next + reach), best = 0;
        float loud = -1;
        for (int i = from < 0 ? 0 : from; i <= to && i < (int)n; i++) if (v[i] > loud) { loud = v[i]; best = i; }
        // Where nothing is struck it goes on at the pace it has.
        if (loud <= 0.15f) continue;
        double found = best;
        if (best > 0 && best + 1 < (int)n) found += peak_shift(v[best - 1], v[best], v[best + 1]);
        at = next + 0.20 * (found - next);
        each = held(each + 0.01 * (found - next), lag * 0.97, lag * 1.03);
        if (paces) paces[n_paces++] = each;
    }
    *pace = n_paces >= 8 ? percentile(paces, n_paces, 0.5) : 0;
    free(paces);
    return count;
}

// The steady grid that fits the beats of [from, to) best, in seconds.
static void grid_fit(const double *beats, size_t n, size_t downbeat, double from, double to, double *bpm, double *first) {
    double sx = 0, sy = 0, sxx = 0, sxy = 0, count = 0;
    for (size_t i = 0; i < n; i++) if (beats[i] >= from && beats[i] < to) {
        double x = (double)i;
        sx += x; sy += beats[i]; sxx += x * x; sxy += x * beats[i]; count++;
    }
    double under = count * sxx - sx * sx;
    if (count < 16 || under <= 0) return;
    double each = (count * sxy - sx * sy) / under, base = (sy - each * sx) / count;
    if (!(each > 0)) return;
    *bpm = 60 / each;
    *first = base + each * (double)downbeat;
}

static bool beats_read(Study *r, const float *s, size_t n, double seconds) {
    if (n < ONSET_FRAME) return true;
    const size_t frames = 1 + (n - ONSET_FRAME) / ONSET_HOP, most = (size_t)(seconds * 4) + 16;
    if (frames < 64) return true;
    float *full = malloc(frames * sizeof *full), *low = malloc(frames * sizeof *low);
    double *beats = malloc(most * sizeof *beats);
    bool ok = full && low && beats && onsets_read(s, frames, full, low);
    if (!ok) goto done;

    const size_t heard = frames < (size_t)(ONSET_RATE * 180) ? frames : (size_t)(ONSET_RATE * 180);
    enum { LEAST = (int)(STUDY_RATE * 60 / (ONSET_HOP * 200)), MOST = (int)(STUDY_RATE * 60 / (ONSET_HOP * 70)) + 1 };
    double scores[MOST + 1] = {0};
    int best = LEAST;
    for (int lag = LEAST; lag <= MOST; lag++) {
        double bpm = ONSET_RATE * 60 / lag;
        scores[lag] = repeats(full, heard, (size_t)lag) + 0.42 * repeats(full, heard, (size_t)lag * 2) + 0.08 * exp(-pow((bpm - 118) / 75, 2));
        if (scores[lag] > scores[best]) best = lag;
    }
    // A pattern of two beats repeats as well as a beat does, so half and double are weighed again.
    double top = -1;
    int chosen = best;
    for (int i = -1; i <= 1; i++) {
        int lag = i < 0 ? (int)lround(best * 0.5) : i ? best * 2 : best;
        if (lag < LEAST || lag > MOST) continue;
        double away = log2(ONSET_RATE * 60 / lag / 120) / 0.7, score = repeats(full, heard, (size_t)lag) * exp(-0.5 * away * away);
        if (score > top) { top = score; chosen = lag; }
    }
    best = chosen;
    double lag = best;
    if (best > LEAST && best < MOST) lag += peak_shift(repeats(full, heard, (size_t)best - 1), repeats(full, heard, (size_t)best), repeats(full, heard, (size_t)best + 1));

    const size_t opening = frames < (size_t)(ONSET_RATE * 30) ? frames : (size_t)(ONSET_RATE * 30);
    double strength, pace, last = seconds * ONSET_RATE;
    double first = first_beat(best_phase(full, opening, lag, &strength), lag, r->start);
    size_t count = follow_beats(full, frames, first * ONSET_RATE, lag, last, beats, most, &pace);
    if (pace > 0) {
        // Once more with the pace that was learnt, from a beat that fits the whole song.
        lag = pace;
        first = first_beat(best_phase(full, frames, lag, &strength), lag, r->start);
        count = follow_beats(full, frames, first * ONSET_RATE, lag, last, beats, most, &pace);
    }
    // Which of four beats is the first: the one with the most bass, for that is where the kick is.
    size_t downbeat = 0;
    double loudest = -1;
    for (size_t offset = 0; offset < 4; offset++) {
        double sum = 0;
        size_t hits = 0;
        for (size_t i = offset; i < count && i < 256; i += 4, hits++) sum += onset_at(low, frames, beats[i]) + 0.4 * onset_at(full, frames, beats[i]);
        sum /= (double)(hits ? hits : 1);
        if (sum > loudest) { loudest = sum; downbeat = offset; }
    }
    // An onset belongs to the middle of its frame.
    const double centre = ONSET_FRAME / (2.0 * STUDY_RATE);
    for (size_t i = 0; i < count; i++) beats[i] = beats[i] / ONSET_RATE + centre;
    double other = 0;
    for (int i = LEAST; i <= MOST; i++) if (abs(i - best) > 2) other = fmax(other, scores[i]);
    double apart = (scores[best] - other) / fmax(0.05, scores[best]);
    double bpm = ONSET_RATE * 60 / lag;
    if (!isfinite(bpm) || bpm < 60 || bpm > 220) goto done;
    r->bpm = bpm;
    r->beat = 60 / bpm;
    r->confidence = held(0.35 * scores[best] + 0.35 * strength + 0.3 * fmax(0, apart), 0, 1);
    r->first_beat = count > downbeat ? beats[downbeat] : first + centre;
    // One steady grid does not fit a whole song that people played: its two ends get their own.
    r->head.bpm = r->tail.bpm = bpm;
    r->head.downbeat = r->tail.downbeat = r->first_beat;
    r->head.confidence = r->tail.confidence = r->confidence;
    grid_fit(beats, count, downbeat, r->start, r->start + 60, &r->head.bpm, &r->head.downbeat);
    size_t bars = 0;
    while (downbeat + (bars + 1) * 4 < count && beats[downbeat + (bars + 1) * 4] < r->end - 60) bars++;
    // Whole phrases of eight bars, so that they are counted from the same bar at both ends.
    bars = bars / 8 * 8;
    grid_fit(beats, count, downbeat + bars * 4, r->end - 60, r->end, &r->tail.bpm, &r->tail.downbeat);
done:
    free(full);
    free(low);
    free(beats);
    return ok;
}

// The key, from how much there is of each of the twelve notes.
static bool key_read(Study *r, const float *s, size_t n) {
    enum { FRAME = 4096 };
    const size_t hop = STUDY_RATE * 65 / 100, from = (size_t)(r->start * STUDY_RATE), to = (size_t)fmin((double)n, r->end * STUDY_RATE);
    Fft f = {0};
    Complex *v = malloc(FRAME * sizeof *v);
    int note[FRAME / 2];
    double notes[12] = {0}, all = 0;
    bool ok = v && fft_open(&f, FRAME);
    for (int bin = 1; bin < FRAME / 2; bin++) {
        double hz = (double)bin * STUDY_RATE / FRAME;
        note[bin] = hz < 45 || hz > 5000 ? -1 : (((int)round(69 + 12 * log2(hz / 440))) % 12 + 12) % 12;
    }
    for (size_t at = from; ok && at + FRAME <= to; at += hop > FRAME ? hop : FRAME) {
        double sum = 0;
        for (size_t i = 0; i < FRAME; i++) {
            float x = s[at + i];
            sum += (double)x * x;
            v[i] = (Complex){ x * (float)(0.5 - 0.5 * cos(2 * STUDY_PI * (double)i / (FRAME - 1))), 0 };
        }
        double loud = sqrt(sum / FRAME);
        if (loud < 0.0025) continue;
        fft_run(&f, v);
        for (int bin = 1; bin < FRAME / 2; bin++) if (note[bin] >= 0) notes[note[bin]] += log1p((double)v[bin].re * v[bin].re + (double)v[bin].im * v[bin].im) * loud;
    }
    fft_close(&f);
    free(v);
    if (!ok) return false;
    for (int i = 0; i < 12; i++) all += notes[i];
    if (all <= 0) return true;
    static const double major[12] = {6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88};
    static const double minor[12] = {6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17};
    double best = 0, next = 0;
    for (int key = 0; key < 24; key++) {
        double score = 0;
        for (int i = 0; i < 12; i++) score += notes[i] / all * (key & 1 ? minor : major)[(i + 12 - key / 2) % 12];
        if (score > best) { next = best; best = score; r->key = key; } else next = fmax(next, score);
    }
    r->key_confidence = held((best - next) / fmax(0.01, best) * 4, 0, 1);
    return true;
}

// A passage that goes quiet and comes back is not the end of the song.
static bool comes_back(const Envelope *e, size_t from, size_t sustain) {
    bool quiet = false;
    for (size_t i = from; i + sustain <= e->n; i++) {
        double x = average(e->levels, e->n, i, i + sustain);
        if (x < e->reference * 0.38) quiet = true;
        else if (quiet && x >= e->reference * 0.72) return true;
    }
    return false;
}

// Where the intro ends and the outro starts, on the bars.
static double on_bar(const Study *r, double t, double downbeat, double beat) { return r->beat > 0 ? downbeat + round((t - downbeat) / (beat * 4)) * beat * 4 : t; }
static void parts_read(Study *r, const Envelope *e) {
    const size_t four = 16, first = (size_t)(r->start / ENVELOPE_STEP), sustain = 12;
    const double phrase = r->beat > 0 ? r->beat * 32 : 16, from = r->beat > 0 ? r->first_beat : r->start;
    size_t strong = first;
    for (size_t i = first; i + four <= e->n; i++) if (average(e->levels, e->n, i, i + four) >= e->reference * 0.62) { strong = i; break; }
    double intro = fmax(from + phrase, (double)strong * ENVELOPE_STEP);
    r->intro_end = held(on_bar(r, intro, r->head.downbeat, 60 / fmax(1, r->head.bpm)), r->start, fmax(r->start, fmin(r->end, 48)));
    double outro = fmax(r->intro_end, r->end - phrase);
    for (size_t i = (size_t)(fmax(r->intro_end, r->end * 0.6) / ENVELOPE_STEP); i + four < e->n; i++) {
        if (average(e->levels, e->n, i, i + four) >= e->reference * 0.68 || average(e->levels, e->n, i, e->n) >= e->reference * 0.72) continue;
        if (!comes_back(e, i, sustain)) { outro = (double)i * ENVELOPE_STEP; break; }
    }
    r->outro_start = held(on_bar(r, outro, r->tail.downbeat, 60 / fmax(1, r->tail.bpm)), r->intro_end, fmax(r->intro_end, r->end));
}

// Everything about the `n` samples at STUDY_RATE. The answer is a list of numbers: the 19 of
// `Study`, how many points of energy there are, those as pairs of a time and a share of the song's
// loud parts, and then its level, STUDY_LEVELS to a second, -60 to 0 dB as 0 to 1. NULL without memory.
static double *study_run(const float *s, size_t n, bool whole, size_t *len) {
    Study r = { .key = -1, .seconds = (double)n / STUDY_RATE };
    Envelope e = {0};
    double *out = NULL;
    if (!envelope_read(&e, s, n, r.seconds)) goto done;
    r.start = e.start;
    r.end = e.end;
    if (!beats_read(&r, s, n, r.seconds) || !key_read(&r, s, n)) goto done;
    parts_read(&r, &e);
    const size_t stride = (e.n + 239) / 240 ? (e.n + 239) / 240 : 1, points = (e.n + stride - 1) / stride;
    const size_t step = STUDY_RATE / STUDY_LEVELS, levels = n / step;
    *len = STUDY_HEAD + points * 2 + levels;
    out = calloc(*len, sizeof *out);
    if (!out) goto done;
    const double head[] = { r.seconds, whole, r.bpm, r.beat, r.first_beat, r.confidence, r.key, r.key_confidence, r.start, r.intro_end, r.outro_start, r.end,
        r.head.bpm, r.head.downbeat, r.head.confidence, r.tail.bpm, r.tail.downbeat, r.tail.confidence, STUDY_LEVELS, (double)points };
    _Static_assert(sizeof head / sizeof *head == STUDY_HEAD, "as many as study.blood reads");
    memcpy(out, head, sizeof head);
    double *at = out + STUDY_HEAD;
    for (size_t i = 0; i < e.n; i += stride) {
        *at++ = (double)i * ENVELOPE_STEP;
        *at++ = held(e.levels[i] / fmax(1e-6, e.reference), 0, 1.5);
    }
    for (size_t i = 0; i < levels; i++) {
        double sum = 0;
        for (size_t j = i * step; j < (i + 1) * step; j++) sum += (double)s[j] * s[j];
        double loud = sqrt(sum / (double)step);
        *at++ = loud > 1e-6 ? held(1 + 20 * log10(loud) / 60, 0, 1) : 0;
    }
done:
    free(e.levels);
    return out;
}
