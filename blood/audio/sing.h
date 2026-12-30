// Who sings and who plays: a thread that stays ahead of the songs on both decks and says how much of the sound is the voice, for
// `stems.h`. From `KaraokeMasks.kt`, `StemSeparator.kt` and `KaraokeDevice.kt`.
//
// The voice comes from the model that Automix has too. A strong machine can have the larger one, SCNet (MIT,
// github.com/starrytong/SCNet), which tells the drums, the bass and the rest apart as well: the app fetches it when asked.
enum {
    STEM_SAMPLES = 343980, STEM_PADDED = 345088, STEM_FRAMES = STEM_PADDED / CUT_HOP + 1, STEM_CORES = 8,
    SING_STEMS = 1, SING_SLOW = 2, SING_PREPARES = 4, SING_SINGS = 8, SING_PLAIN = 16, SING_FAILED = 32,
};
#define STEM_SPEED 1.8  // so much faster than the song it has to be

static struct {
    char *model;          // the larger one, once it is here
    bool slow, running;
    int threads;
} singer = { .threads = 2 };

static void masks_free(Masks *m) {
    if (!m) return;
    for (int i = 0; i < SHARES; i++) free(m->kept[i].share);
    if (m->decoder) { ma_decoder_uninit(m->decoder); free(m->decoder); }
    packed_free(m->packed);
    stream_free(m->stream);
    free(m->name);
    free(m);
}
// Lets go of what is known of the song on a deck. Under `g.lock`.
static void sing_forget(int which) {
    Masks *m = cuts[which].masks;
    cuts[which].masks = NULL;
    if (!m) return;
    m->over = true;
    if (!m->users) masks_free(m);
}
// Where the models can't help, the plain way does.
static void sing_choose(void) { voice_set(sing.on && (sing.plain || g.deck[g.live].live) ? 1 - sing.level[VOCALS] : 0); }

// The next piece that is wanted of a song, or -1. What is behind it, and far ahead of it, goes.
static int64_t sing_next(Masks *m) {
    const double step = share_step(m->stems);
    const int64_t now = share_index(m->wanted, step);
    // Who is late goes on from where the song will be by then.
    const bool here = share_find(m, now);
    const int64_t first = here ? now : share_index(m->wanted + m->took, step), most = m->stems ? 3 : 2;
    for (int i = 0; i < SHARES; i++) {
        Share *s = &m->kept[i];
        if (s->share && (s->index < now || s->index >= now + SHARES)) { free(s->share); *s = (Share){0}; }
    }
    for (int64_t i = first; i < first + most; i++) if (i <= m->last && !share_find(m, i)) return i;
    return -1;
}

static uint32_t masks_read(void *from, float *out, uint32_t n) {
    Masks *m = from;
    ma_uint64 got = 0;
    if (m->stream) got = stream_read(m->stream, out, n);
    else if (m->packed) got = packed_read(m->packed, out, n);
    else if (m->decoder) ma_decoder_read_pcm_frames(m->decoder, out, n, &got);
    return (uint32_t)got;
}
static bool masks_open(Masks *m) {
    if (m->stream || m->packed || m->decoder) return true;
    if (!m->name) return false;
    const uint8_t *path = (const uint8_t *)m->name;
    m->packed = open_packed(path, strlen(m->name));
    if (!m->packed) m->decoder = open_file(path, strlen(m->name));
    return m->packed || m->decoder;
}
static bool masks_seek(Masks *m, uint64_t to) {
    if (m->stream) stream_seek(m->stream, to);
    else if (m->packed) packed_seek(m->packed, to);
    else return ma_decoder_seek_to_pcm_frame(m->decoder, to) == MA_SUCCESS;
    return true;
}

static uint8_t part_of_all(float x) { return (uint8_t)(held(x, 0, 1) * 255 + 0.5); }

// The voice of up to HEAR_SPAN samples, from the model of `hear.h`.
static bool sing_voice(void *session, const int16_t *s, size_t n, Share *out) {
    static const char *const names[] = {"target_magnitude"};
    const size_t all = (size_t)2 * SING_BINS * SING_FRAMES;
    // As in `sing_read`: less than this has no two sides to mirror. It is nothing one could sing to.
    if (n <= SING_FFT / 2 + 1) return false;
    out->frames = (uint32_t)sing_frames(n);
    out->parts = 1;
    out->share = calloc((size_t)out->frames * 2, SING_BINS);
    if (!out->share) return false;
    if (!session) {
        // For tests: what is above 2 kHz.
        for (size_t f = 0; f < (size_t)out->frames * 2; f++) memset(out->share + f * SING_BINS + 186, (int)(hear_pretend.voice * 255), SING_BINS - 186);
        return true;
    }
    float *mix = malloc(all * sizeof *mix);
    void *value = NULL;
    bool ok = mix && sing_read(s, n, mix) && ort_run(session, "mix_magnitude", mix, all, (int64_t[]){1, 2, SING_BINS, SING_FRAMES}, 4, names, 1, &value);
    const float *voice = ok ? ort_answer(value, all) : NULL;
    if (voice) for (size_t frame = 0; frame < out->frames; frame++) for (size_t side = 0; side < 2; side++) for (size_t bin = 0; bin < SING_BINS; bin++) {
        size_t at = (side * SING_BINS + bin) * SING_FRAMES + frame;
        out->share[(frame * 2 + side) * SING_BINS + bin] = mix[at] > 1e-6f ? part_of_all(voice[at] / mix[at]) : 0;
    }
    if (ort.table) ort_free(ORT_FREE_VALUE, value);
    free(mix);
    return voice;
}

// All four, of up to STEM_SAMPLES: a plain square window, both sides mirrored at the ends, and the whole of it brought to one
// loudness.
static bool sing_stems(void *session, const int16_t *s, size_t n, Share *out) {
    const size_t cell = (size_t)CUT_BINS * STEM_FRAMES, all = 4 * cell, answers = STEMS * all;
    float *in = malloc(all * sizeof *in), *padded = malloc((STEM_PADDED + CUT_FFT) * 2 * sizeof *padded);
    Complex *v = malloc(CUT_FFT * sizeof *v);
    char name[64], given[64];
    const char *names[] = {given};
    void *value = NULL;
    out->frames = (uint32_t)((n - 1) / CUT_HOP + 1);
    out->parts = STEMS;
    out->share = malloc((size_t)out->frames * 2 * STEMS * CUT_BINS);
    bool ok = in && padded && v && out->share && ort_name(session, ORT_IN_NAME, name, sizeof name) && ort_name(session, ORT_OUT_NAME, given, sizeof given);
    const float *stems = NULL;
    double mean = 0, wide = 0;
    if (ok) {
        for (int64_t i = 0; i < STEM_PADDED + CUT_FFT; i++) {
            size_t at = mirrored(i - CUT_FFT / 2, STEM_PADDED);
            for (int side = 0; side < 2; side++) padded[i * 2 + side] = at < n ? s[at * 2 + (size_t)side] / 32768.0f : 0;
        }
        for (size_t frame = 0; frame < STEM_FRAMES; frame++) {
            const float *p = padded + frame * CUT_HOP * 2;
            for (int i = 0; i < CUT_FFT; i++) v[i] = (Complex){ p[i * 2], p[i * 2 + 1] };
            fft_run(&sing.fft, v);
            for (size_t k = 0; k < CUT_BINS; k++) {
                // Both sides out of one transform, each divided by the root of its length, 64.
                Complex a = v[k], b = v[(CUT_FFT - k) % CUT_FFT];
                in[k * STEM_FRAMES + frame] = (a.re + b.re) / 128;
                in[cell + k * STEM_FRAMES + frame] = (a.im - b.im) / 128;
                in[2 * cell + k * STEM_FRAMES + frame] = (a.im + b.im) / 128;
                in[3 * cell + k * STEM_FRAMES + frame] = (b.re - a.re) / 128;
            }
        }
        for (size_t i = 0; i < all; i++) mean += in[i];
        mean /= (double)all;
        for (size_t i = 0; i < all; i++) wide += (in[i] - mean) * (in[i] - mean);
        wide = sqrt(wide / (double)(all - 1));
        for (size_t i = 0; i < all; i++) in[i] = (float)((in[i] - mean) / (1e-5 + wide));
        ok = ort_run(session, name, in, all, (int64_t[]){1, 4, CUT_BINS, STEM_FRAMES}, 4, names, 1, &value);
        stems = ok ? ort_answer(value, answers) : NULL;
    }
    if (stems) for (size_t frame = 0; frame < out->frames; frame++) for (size_t side = 0; side < 2; side++) for (size_t k = 0; k < CUT_BINS; k++) {
        float power[STEMS], sum = 0;
        for (size_t i = 0; i < STEMS; i++) {
            const float *part = stems + (i * 4 + side * 2) * cell + k * STEM_FRAMES + frame;
            float re = part[0] * (float)wide + (float)mean, im = part[cell] * (float)wide + (float)mean;
            sum += power[i] = re * re + im * im;
        }
        for (size_t i = 0; i < STEMS; i++) out->share[((frame * 2 + side) * STEMS + i) * CUT_BINS + k] = part_of_all(sum > 0 ? power[i] / sum : 0.25f);
    }
    if (ort.table) ort_free(ORT_FREE_VALUE, value);
    free(in);
    free(padded);
    free(v);
    return stems;
}

// A machine that has the memory and the cores for the larger model.
static bool sing_strong(void) {
#if defined(_WIN32)
    MEMORYSTATUSEX m = { .dwLength = sizeof m };
    SYSTEM_INFO i;
    GetSystemInfo(&i);
    return GlobalMemoryStatusEx(&m) && m.ullTotalPhys >= 7000000000ull && i.dwNumberOfProcessors >= STEM_CORES;
#elif defined(__OBJC__)
    return NSProcessInfo.processInfo.physicalMemory >= 7000000000ull && NSProcessInfo.processInfo.processorCount >= 6;
#else
    return (double)sysconf(_SC_PHYS_PAGES) * (double)sysconf(_SC_PAGESIZE) >= 7e9 && sysconf(_SC_NPROCESSORS_CONF) >= STEM_CORES;
#endif
}

enum { PIECE_READY, PIECE_LATER, PIECE_OVER, PIECE_FAILED };
static int sing_piece(Masks *m, int64_t index, bool stems, void *session, Share *out) {
    if (!masks_open(m)) return PIECE_FAILED;
    // A step is a whole number of samples at both rates.
    const uint64_t from = (uint64_t)index * (stems ? RATE / 10 * 73 : RATE / 10 * 216);
    Piece p = { .room = stems ? STEM_SAMPLES : HEAR_SPAN };
    static const atomic_bool never;
    int r = PIECE_FAILED;
    if (!masks_seek(m, from)) return index ? PIECE_OVER : PIECE_FAILED;
    p.s = malloc(p.room * 2 * sizeof *p.s);
    if (p.s && piece_read(&p, masks_read, m, &never)) {
        if (p.n < p.room && m->stream && m->stream->stalled) r = PIECE_LATER;
        else if (p.n <= CUT_FFT) r = index ? PIECE_OVER : PIECE_FAILED;
        else {
            *out = (Share){ .index = index };
            r = (stems && session ? sing_stems(session, p.s, p.n, out) : sing_voice(session, p.s, p.n, out)) ? PIECE_READY : PIECE_FAILED;
            if (r != PIECE_READY) { free(out->share); out->share = NULL; }
        }
    }
    free(p.s);
    return r;
}

static double sing_clock(void) {
    static ma_timer t;
    static bool begun;
    if (!begun) { ma_timer_init(&t); begun = true; }
    return ma_timer_get_time_in_seconds(&t);
}

static void sing_work(void) {
#ifdef __SSE2__
    _mm_setcsr(_mm_getcsr() | 0x8040);
#endif
    void *session = NULL;
    bool loaded = false, stems = false;
    int threads = 0;
    for (;;) {
        ma_mutex_lock(&g.lock);
        if (!sing.on) { singer.running = false; ma_mutex_unlock(&g.lock); break; }
        const bool wants = singer.model && !singer.slow;
        const int many = wants ? singer.threads : 1;
        const double now = sing_clock();
        Masks *m = NULL;
        int64_t index = -1;
        for (int i = 0; i < 2 && index < 0; i++) {
            m = cuts[i ? !g.live : g.live].masks;
            if (!m || m->failed || now < m->retry) continue;
            if (m->stems != wants) {
                // The pieces of the other model are of another length.
                for (int k = 0; k < SHARES; k++) { free(m->kept[k].share); m->kept[k] = (Share){0}; }
                m->stems = wants;
                m->last = INT64_MAX;
                m->took = 0;
            }
            index = sing_next(m);
        }
        if (index >= 0) m->users++;
        char *model = wants && index >= 0 ? kept_name((const uint8_t *)singer.model, strlen(singer.model)) : NULL;
        ma_mutex_unlock(&g.lock);
        if (index < 0) { ma_sleep(80); continue; }

        const bool pretend = hear_pretend.on;
        if (!pretend && (!loaded || stems != wants || threads != many)) {
            if (session) ort_free(ORT_FREE_SESSION, session);
            session = wants ? model ? ort_load(model, many) : NULL : ort_load("vocals_umxhq_int8.onnx", many);
            loaded = true;
            stems = wants;
            threads = many;
        }
        free(model);
        const bool here = pretend || session;
        const double began = sing_clock();
        Share share = {0};
        const int r = here ? sing_piece(m, index, wants, pretend ? NULL : session, &share) : PIECE_FAILED;
        const double took = sing_clock() - began;

        ma_mutex_lock(&g.lock);
        m->users--;
        if (r == PIECE_READY && !m->over) {
            m->took = took;
            for (int i = 0; i < SHARES; i++) if (!m->kept[i].share) { m->kept[i] = share; share.share = NULL; break; }
        } else if (r == PIECE_LATER) m->retry = sing_clock() + 0.4;
        else if (r == PIECE_OVER) m->last = index - 1;
        // The larger model that doesn't work leaves it to the other one; without that, the plain way has to do.
        else if (r == PIECE_FAILED && wants) singer.slow = true;
        else if (r == PIECE_FAILED && !here) { sing.plain = true; sing_choose(); }
        else if (r == PIECE_FAILED) m->failed = true;
        if (r == PIECE_READY && wants && share_step(true) < took * STEM_SPEED) {
            // Once more with more threads, when it was close.
            if (singer.threads == 2 && share_step(true) >= took * STEM_SPEED / 2) singer.threads = 4;
            else singer.slow = true;
        }
        const bool over = m->over && !m->users, stop = sing.plain;
        ma_mutex_unlock(&g.lock);
        free(share.share);
        if (over) masks_free(m);
        if (stop) ma_sleep(200);
    }
    if (session) ort_free(ORT_FREE_SESSION, session);
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}
static ma_thread_result MA_THREADCALL sing_thread(void *data) { (void)data; sing_work(); return (ma_thread_result)0; }

// Makes sure that somebody listens to what is on the decks. On the window's thread.
static void sing_follow(void) {
    if (!g.ready || !sing.on) return;
    bool start = false;
    ma_mutex_lock(&g.lock);
    for (int i = 0; i < 2; i++) {
        const Deck *d = &g.deck[i];
        if (cuts[i].masks || !on_deck(d) || d->live) continue;
        Masks *m = calloc(1, sizeof *m);
        if (!m) continue;
        m->last = INT64_MAX;
        m->wanted = (double)d->at / RATE;
        if (d->stream) m->stream = stream_share(d->stream);
        else if (d->name) m->name = kept_name((const uint8_t *)d->name, strlen(d->name));
        m->failed = !m->stream && !m->name;
        cuts[i].masks = m;
    }
    sing_choose();
    if (!singer.running && !sing.plain) start = singer.running = true;
    ma_mutex_unlock(&g.lock);
    ma_thread t;
    if (!start) return;
    if (ma_thread_create(&t, ma_thread_priority_normal, 0, sing_thread, NULL, NULL) != MA_SUCCESS) {
        ma_mutex_lock(&g.lock);
        singer.running = false;
        sing.plain = true;
        sing_choose();
        ma_mutex_unlock(&g.lock);
        return;
    }
#ifndef MA_WIN32
    pthread_detach(t);
#else
    CloseHandle(t);
#endif
}

// Karaoke on or off, and how loud the drums, the bass, the rest and the voice are: 1 is as recorded, 0 is gone.
void bc_audio_sing(bool on, const float *level, size_t n) {
    if (!g.ready || n != STEMS) return;
    for (size_t i = 0; i < n; i++) if (!(level[i] >= 0) || level[i] > 1) return;
    ma_mutex_lock(&g.lock);
    sing.on = on && cut_ready();
    memcpy(sing.level, level, sizeof sing.level);
    sing.plain = !hear_pretend.on && atomic_load(&ort.gone);
    if (!sing.on) for (int i = 0; i < 2; i++) sing_forget(i);
    sing_choose();
    ma_mutex_unlock(&g.lock);
    sing_follow();
}

// Where the larger model is, or "" for none; and whether it was too slow here before.
void bc_audio_sing_model(const uint8_t *path, size_t len, bool slow) {
    if (!g.ready) return;
    char *fresh = len ? kept_name(path, len) : NULL;
    ma_mutex_lock(&g.lock);
    char *old = singer.model;
    singer.model = fresh;
    singer.slow = slow;
    ma_mutex_unlock(&g.lock);
    free(old);
}
bool bc_audio_sing_strong(void) { return sing_strong(); }

// What it is doing, as SING_*.
uint32_t bc_audio_sings(void) {
    if (!g.ready) return 0;
    ma_mutex_lock(&g.lock);
    uint32_t is = singer.slow ? SING_SLOW : 0, parts = 0;
    if (sing.on && (sing.plain || g.deck[g.live].live)) is |= SING_PLAIN;
    else if (sing.on) {
        const Masks *m = cuts[g.live].masks;
        if (singer.model && !singer.slow) is |= SING_STEMS;
        is |= !m ? 0 : m->failed ? SING_FAILED : cuts[g.live].over || share_at(m, m->wanted, &parts) || share_index(m->wanted, share_step(m->stems)) > m->last ? SING_SINGS : SING_PREPARES;
    }
    ma_mutex_unlock(&g.lock);
    return is;
}
