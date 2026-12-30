// A song's own samples: at its own rate, whole numbers where the file has them, untouched by what `player.c` does
// to sound. `exact.h` brings them to a DAC. A FLAC, WAV or MP3 is opened a second time for it; what is in memory
// already is read where it is, so only one of the two ways may read a deck at a time.
typedef struct {
    ma_dr_flac *flac;
    ma_dr_wav wav;
    ma_decoder *lossy;
    // The deck's own.
    Packed *packed;
    Stream *stream;
    bool has_wav, opus;
    uint32_t rate, channels;
    uint32_t bits;     // of a sample; 0 for one that is no whole number, as what comes out of a lossy file
    uint64_t at;       // frames, at `rate`
    uint64_t skip;     // to pass over before the ones wanted
    int32_t whole[ALAC_FRAMES * ALAC_SIDES];  // what Apple Lossless decodes to, where a float is too small for it
} Plain;

static void plain_free(Plain *p) {
    if (!p) return;
    if (p->flac) ma_dr_flac_close(p->flac);
    if (p->has_wav) ma_dr_wav_uninit(&p->wav);
    if (p->lossy) { ma_decoder_uninit(p->lossy); free(p->lossy); }
    if (p->packed && p->packed->alac) p->packed->alac->whole = NULL;
    free(p);
}

// Only one side, or two: more would have to be mixed.
static Plain *plain_fits(Plain *p) {
    if (p->rate >= 7000 && p->rate <= 768000 && (p->channels == 1 || p->channels == 2) && p->bits <= 32) return p;
    plain_free(p);
    return NULL;
}

// A file `player.c` has open with miniaudio. NULL when its samples can't be had.
static Plain *plain_open(const char *name) {
    Plain *p = calloc(1, sizeof *p);
    if (!p) return NULL;
#ifdef _WIN32
    wchar_t wide[4096];
    if (!MultiByteToWideChar(CP_UTF8, 0, name, -1, wide, 4096)) { free(p); return NULL; }
    p->flac = ma_dr_flac_open_file_w(wide, NULL);
    p->has_wav = !p->flac && ma_dr_wav_init_file_w(&p->wav, wide, NULL);
#else
    p->flac = ma_dr_flac_open_file(name, NULL);
    p->has_wav = !p->flac && ma_dr_wav_init_file(&p->wav, name, NULL);
#endif
    if (p->flac) {
        p->rate = p->flac->sampleRate;
        p->channels = p->flac->channels;
        p->bits = p->flac->bitsPerSample;
        return plain_fits(p);
    }
    if (p->has_wav) {
        p->rate = p->wav.sampleRate;
        p->channels = p->wav.channels;
        if (p->wav.translatedFormatTag == MA_DR_WAVE_FORMAT_PCM) p->bits = p->wav.bitsPerSample;
        return plain_fits(p);
    }
    p->lossy = malloc(sizeof *p->lossy);
    ma_decoder_config c = ma_decoder_config_init(ma_format_f32, 0, 0);
    with_dsd(&c);
#ifdef _WIN32
    bool ok = p->lossy && ma_decoder_init_file_w(wide, &c, p->lossy) == MA_SUCCESS;
#else
    bool ok = p->lossy && ma_decoder_init_file(name, &c, p->lossy) == MA_SUCCESS;
#endif
    if (!ok) { free(p->lossy); free(p); return NULL; }
    p->rate = p->lossy->outputSampleRate;
    p->channels = p->lossy->outputChannels;
    return plain_fits(p);
}

// One the deck has in memory. It loses its place there: seek it after.
static Plain *plain_borrow(Packed *packed, Stream *stream) {
    Plain *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->packed = packed;
    p->stream = stream;
    if (stream || packed->opus) {
        p->opus = true;
        p->rate = RATE;
        p->channels = 2;
        return p;
    }
    if (packed->alac) {
        p->rate = packed->alac->rate;
        p->channels = packed->alac->channels;
        p->bits = packed->alac->bits;
        packed->alac->whole = p->whole;
        return plain_fits(p);
    }
    // The others say it with their first sound.
    packed_seek(packed, 0);
    if (!packed_step(packed)) { free(p); return NULL; }
    p->rate = packed->rate;
    p->channels = packed->channels;
    return plain_fits(p);
}

static uint64_t scaled(uint64_t x, uint64_t to, uint64_t from) { return (uint64_t)((double)x * (double)to / (double)from + 0.5); }

static void plain_seek(Plain *p, uint64_t frame) {
    p->skip = 0;
    Packed *k = p->packed;
    if (p->flac) { if (p->flac->totalPCMFrameCount && frame > p->flac->totalPCMFrameCount) frame = p->flac->totalPCMFrameCount; ma_dr_flac_seek_to_pcm_frame(p->flac, frame); }
    else if (p->has_wav) ma_dr_wav_seek_to_pcm_frame(&p->wav, frame);
    else if (p->lossy) ma_decoder_seek_to_pcm_frame(p->lossy, frame);
    else if (p->stream) stream_seek(p->stream, frame);
    else if (p->opus) packed_seek(k, frame);
    else if (k->vorbis) {
        packed_seek(k, 0);
        if (frame) stb_vorbis_seek(k->vorbis, (unsigned)frame);
    } else if (k->alac) {
        // Every packet has as many frames, but the last.
        uint64_t to = frame + scaled(k->from, p->rate, k->scale);
        k->raw_at = k->raw_len = k->pcm_at = k->pcm_len = 0;
        k->next = to / k->alac->frames < k->n ? (uint32_t)(to / k->alac->frames) : k->n;
        p->skip = to % k->alac->frames;
    } else {
        // AAC: from a little before, as `packed_seek` does, whose count is in the player's frames.
        packed_seek(k, scaled(frame, RATE, p->rate));
        k->skip = 0;
        uint64_t to = frame + scaled(k->start, p->rate, RATE), from = k->next < k->n ? scaled(k->packets[k->next].time, p->rate, RATE) : to;
        p->skip = to > from ? to - from : 0;
    }
    p->at = frame;
}

static int32_t rounded(float x, uint32_t bits) {
    double most = (double)(1ull << (bits - 1)), v = rint((double)x * most);
    if (!(v < most)) v = most - 1;
    if (v < -most) v = -most;
    return (int32_t)((uint32_t)(int32_t)v << (32 - bits));
}

// Up to `n` frames, for two sides, at the top of 32 bits. What is no whole number is rounded once, to `bits`. Fewer
// means the song is over, or, for a stream, that it has to wait.
static uint32_t plain_read(Plain *p, int32_t *out, uint32_t n, uint32_t bits) {
    float loose[CHUNK * 2];
    if (n > CHUNK) n = CHUNK;
    uint32_t got = 0;
    if (p->flac) got = (uint32_t)ma_dr_flac_read_pcm_frames_s32(p->flac, n, out);
    else if (p->has_wav && p->bits) got = (uint32_t)ma_dr_wav_read_pcm_frames_s32(&p->wav, n, out);
    else if (p->has_wav) got = (uint32_t)ma_dr_wav_read_pcm_frames_f32(&p->wav, n, loose);
    else if (p->lossy) { ma_uint64 some = 0; ma_decoder_read_pcm_frames(p->lossy, loose, n, &some); got = (uint32_t)some; }
    else if (p->stream) got = stream_read(p->stream, loose, n);
    else if (p->opus) got = packed_read(p->packed, loose, n);
    else {
        Packed *k = p->packed;
        uint64_t left = UINT64_MAX;
        if (k->alac) { uint64_t all = scaled(k->till - k->from, p->rate, k->scale); left = all > p->at ? all - p->at : 0; }
        if (n > left) n = (uint32_t)left;
        while (got < n) {
            if (k->raw_at == k->raw_len && !packed_step(k)) break;
            // An AAC can change on the way; what is another song's shape is left out.
            if (k->rate != p->rate || k->channels != p->channels) { k->raw_at = k->raw_len; continue; }
            uint32_t some = k->raw_len - k->raw_at;
            if (p->skip) { if (some > p->skip) some = (uint32_t)p->skip; p->skip -= some; k->raw_at += some; continue; }
            if (some > n - got) some = n - got;
            if (p->bits) memcpy(out + got * p->channels, p->whole + k->raw_at * p->channels, some * p->channels * sizeof *out);
            else memcpy(loose + got * p->channels, k->raw + k->raw_at * p->channels, some * p->channels * sizeof *loose);
            k->raw_at += some;
            got += some;
        }
    }
    p->at += got;
    if (!p->bits) for (uint32_t i = 0; i < got * p->channels; i++) out[i] = rounded(loose[i], bits);
    if (p->channels == 1) for (uint32_t i = got; i--;) out[i * 2] = out[i * 2 + 1] = out[i];
    return got;
}
