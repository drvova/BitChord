// Stretches of a song as they sound, one after another, for the film of a verse: read on a thread of its own, from a file or
// from what is here of a stream. What isn't here stays silent. Part of player.c.
static struct {
    atomic_int state;  // 0 is free, 1 at work, 2 done
    ma_decoder *decoder;
    Packed *packed;
    Stream *stream;
    float *out;
    uint64_t at[2 * 256], frames;  // from and to, in frames
    uint32_t n;
} cut;

static void cut_close(void) {
    if (cut.decoder) { ma_decoder_uninit(cut.decoder); free(cut.decoder); }
    packed_free(cut.packed);
    stream_free(cut.stream);
    cut.decoder = NULL;
    cut.packed = NULL;
    cut.stream = NULL;
}
static ma_thread_result MA_THREADCALL cut_thread(void *data) {
    (void)data;
    enum { SOFT = RATE / 125 };  // so that nothing clicks where two stretches meet
    float *to = cut.out;
    for (uint32_t i = 0; i < cut.n; i++) {
        const uint64_t from = cut.at[2 * i], n = cut.at[2 * i + 1] - from;
        if (cut.stream) stream_seek(cut.stream, from);
        else if (cut.packed) packed_seek(cut.packed, from);
        else ma_decoder_seek_to_pcm_frame(cut.decoder, from);
        for (uint64_t done = 0; done < n;) {
            const uint32_t want = n - done < 4096 ? (uint32_t)(n - done) : 4096;
            ma_uint64 got = 0;
            if (cut.stream) got = stream_read(cut.stream, to + 2 * done, want);
            else if (cut.packed) got = packed_read(cut.packed, to + 2 * done, want);
            else ma_decoder_read_pcm_frames(cut.decoder, to + 2 * done, want, &got);
            if (!got) break;
            done += got;
        }
        for (uint64_t k = 0; k < SOFT && k < n / 2; k++) for (int c = 0; c < 2; c++) {
            const float g = (float)k / SOFT;
            to[2 * k + (uint64_t)c] *= g;
            to[2 * (n - 1 - k) + (uint64_t)c] *= g;
        }
        to += 2 * n;
    }
    cut_close();
    atomic_store(&cut.state, 2);
    return (ma_thread_result)0;
}

// Starts reading. `at` has where each stretch begins and ends, in milliseconds. False when it can't.
bool bc_audio_cut(const uint8_t *path, size_t len, uint32_t stream, const int64_t *at, size_t n) {
    if (atomic_load(&cut.state) || !n || n % 2 || n / 2 > 256) return false;
    cut.frames = 0;
    cut.n = (uint32_t)(n / 2);
    for (size_t i = 0; i < n; i += 2) {
        if (at[i] < 0 || at[i + 1] <= at[i] || at[i + 1] > (int64_t)24 * 3600000) return false;
        cut.at[i] = (uint64_t)at[i] * RATE / 1000;
        cut.at[i + 1] = cut.at[i] + (uint64_t)(at[i + 1] - at[i]) * RATE / 1000;
        cut.frames += cut.at[i + 1] - cut.at[i];
    }
    if (cut.frames > (uint64_t)200 * RATE) return false;
    if (len) {
        cut.stream = open_webm(path, len);
        if (!cut.stream) cut.packed = open_packed(path, len);
        if (!cut.stream && !cut.packed) cut.decoder = open_file(path, len);
    } else {
        Stream *s = find_stream(stream);
        if (s && s->open) cut.stream = stream_share(s);
    }
    if (!cut.stream && !cut.packed && !cut.decoder) return false;
    cut.out = calloc(cut.frames, 2 * sizeof *cut.out);
    ma_thread t;
    atomic_store(&cut.state, 1);
    if (!cut.out || ma_thread_create(&t, ma_thread_priority_low, 0, cut_thread, NULL, NULL) != MA_SUCCESS) {
        cut_close();
        free(cut.out);
        cut.out = NULL;
        atomic_store(&cut.state, 0);
        return false;
    }
#ifndef MA_WIN32
    pthread_detach(t);
#else
    CloseHandle(t);
#endif
    return true;
}
// How many samples came of it, two to a frame, or -1 while it is under way.
int64_t bc_audio_cut_ready(void) { return atomic_load(&cut.state) == 2 ? (int64_t)(2 * cut.frames) : -1; }
// Copies them out, unless `out` is empty, and is ready for more.
void bc_audio_cut_take(float *out, size_t n) {
    if (atomic_load(&cut.state) != 2) return;
    if (n == 2 * cut.frames) memcpy(out, cut.out, n * sizeof *out);
    free(cut.out);
    cut.out = NULL;
    atomic_store(&cut.state, 0);
}
