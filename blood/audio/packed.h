// A song's file that miniaudio does not read, held whole in memory: AAC or Apple Lossless in an MP4 (.m4a), or Dolby Digital in one, and Opus or
// Vorbis in an Ogg. Files can be damaged, so every length is checked against what is there.
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#include "vendor/stb_vorbis.c"
#pragma GCC diagnostic pop
#undef L
#undef C
#undef R
#include "alac.h"
#include "dolby.h"

// `time` is the song's frame, at RATE, that a packet starts with, before `start` is taken off.
typedef struct { uint64_t at, time; uint32_t len; } Packet;

enum { PACKED_MOST = 2048 };  // frames one step makes, at the file's own rate
typedef struct {
    uint8_t *data;
    size_t size;
    uint64_t frames;  // the song's length
    // Opus and AAC.
    Packet *packets;
    uint32_t n, cap, next;
    uint64_t start;   // frames the encoder put in front
    uint64_t skip;    // frames to pass over before the ones wanted
    uint64_t from, till;  // an MP4's song, in its own clock
    uint32_t scale;       // steps of that in a second
    OpusDecoder *opus;
    NeAACDecHandle aac;
    const uint8_t *config;
    size_t config_len;
    stb_vorbis *vorbis;
    // From the file's rate and channels to the player's.
    ma_data_converter convert;
    bool converts;
    uint32_t rate, channels;
    Alac *alac;
    Dolby *dolby;
    float raw[ALAC_FRAMES * ALAC_SIDES];
    uint32_t raw_at, raw_len;  // in frames
    float pcm[OPUS_MOST * 2];
    uint32_t pcm_at, pcm_len;
} Packed;

static bool packed_add(Packed *p, uint64_t at, uint32_t len, uint64_t time) {
    if (p->n == p->cap) {
        uint32_t cap = p->cap ? p->cap * 2 : 4096;
        Packet *more = cap > (1u << 25) ? NULL : realloc(p->packets, cap * sizeof *more);
        if (!more) return false;
        p->packets = more;
        p->cap = cap;
    }
    p->packets[p->n++] = (Packet){ at, time, len };
    return true;
}

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0]; }

// Finds the packets of the Opus in an Ogg, and moves each together, over the headers of the pages it
// was cut in.
static bool ogg_opus(Packed *p) {
    size_t at = 0, to = 0, from = 0;
    uint32_t serial = 0, count = 0;
    uint64_t time = 0, last = 0;
    int gain = 0, error;
    while (p->size - at >= 27 && !memcmp(p->data + at, "OggS", 4)) {
        const uint8_t *head = p->data + at;
        uint32_t of = le32(head + 14), segments = head[26];
        uint64_t granule = (uint64_t)le32(head + 10) << 32 | le32(head + 6);
        if (p->size - at < 27 + segments) break;
        uint8_t lace[255];
        memcpy(lace, head + 27, segments);
        at += 27 + segments;
        size_t body = 0;
        for (uint32_t i = 0; i < segments; i++) body += lace[i];
        if (body > p->size - at) break;
        // A second song behind the first is left out.
        if (!count && !from && !to) serial = of;
        if (of != serial) { at += body; continue; }
        for (uint32_t i = 0; i < segments; i++) {
            memmove(p->data + to, p->data + at, lace[i]);
            to += lace[i];
            at += lace[i];
            if (lace[i] == 255) continue;
            const uint8_t *b = p->data + from;
            size_t n = to - from;
            if (count == 0) {
                if (n < 19 || memcmp(b, "OpusHead", 8) || b[9] < 1 || b[9] > 2 || b[18]) return false;
                p->start = (uint32_t)(b[10] | b[11] << 8);
                gain = (int16_t)(b[16] | b[17] << 8);
            } else if (count > 1 && n) {
                int frames = opus_packet_get_nb_samples(b, (opus_int32)n, RATE);
                if (frames > 0 && frames <= OPUS_MOST) {
                    if (!packed_add(p, from, (uint32_t)n, time)) return false;
                    time += (uint64_t)frames;
                }
            }
            count++;
            from = to;
        }
        if (granule != UINT64_MAX) last = granule;
    }
    if (last > time || last <= p->start) last = time;
    if (!p->n || last <= p->start) return false;
    p->frames = last - p->start;
    p->opus = opus_decoder_create(RATE, 2, &error);
    if (p->opus) opus_decoder_ctl(p->opus, OPUS_SET_GAIN(gain));
    return p->opus;
}

static uint64_t be64(const uint8_t *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }

static bool aac_open(Packed *p) {
    if (p->alac) return true;
    if (p->dolby) { dolby_reset(p->dolby, false); return true; }
    if (p->aac) NeAACDecClose(p->aac);
    p->aac = NeAACDecOpen();
    if (!p->aac) return false;
    NeAACDecConfigurationPtr c = NeAACDecGetCurrentConfiguration(p->aac);
    c->outputFormat = FAAD_FMT_FLOAT;
    c->downMatrix = 1;
    NeAACDecSetConfiguration(p->aac, c);
    unsigned long rate;
    unsigned char channels;
    return NeAACDecInit2(p->aac, (uint8_t *)p->config, (unsigned long)p->config_len, &rate, &channels) >= 0;
}

// What a track of Dolby Digital, plain or Plus, says of itself.
static const uint8_t *dolby_config(const uint8_t *b, size_t len, size_t *n) {
    size_t all, in, most;
    const uint8_t *moov = box_find(b, len, "moov", &all), *trak;
    for (; moov && (trak = box_find(moov, all, "trak", &in)); all -= (size_t)(trak + in - moov), moov = trak + in) {
        const uint8_t *stsd = box_path(trak, in, (const char *const[]){"mdia", "minf", "stbl", "stsd", NULL}, &most);
        for (int plus = 0; stsd && most > 8 && plus < 2; plus++) {
            size_t size;
            const uint8_t *entry = box_find(stsd + 8, most - 8, plus ? "ec-3" : "ac-3", &size);
            if (entry && size > 28) { *n = size; return entry; }
        }
    }
    return NULL;
}

// Finds the frames of the first AAC, Apple Lossless or Dolby Digital track of an MP4.
static bool mp4_song(Packed *p) {
    size_t all, in, n;
    p->config = mp4_config(p->data, p->size, &p->config_len);
    if (!p->config && (p->config = alac_config(p->data, p->size, &p->config_len))) {
        p->alac = malloc(sizeof *p->alac);
        if (!p->alac || !alac_init(p->alac, p->config, p->config_len)) return false;
    }
    if (!p->config && (p->config = dolby_config(p->data, p->size, &p->config_len)) && !(p->dolby = dolby_open())) return false;
    const uint8_t *moov = box_find(p->data, p->size, "moov", &all), *trak, *stbl = NULL, *b;
    if (!p->config || !moov) return false;
    for (; (trak = box_find(moov, all, "trak", &in)); all -= (size_t)(trak + in - moov), moov = trak + in) {
        stbl = box_path(trak, in, (const char *const[]){"mdia", "minf", "stbl", NULL}, &n);
        const uint8_t *end = trak + in;
        if (stbl && p->config > trak && p->config < end) break;
    }
    if (!trak || !stbl) return false;
    size_t stbl_len = n, mdhd_len, stts_len, stsc_len, stsz_len, stco_len, elst_len;
    const uint8_t *mdhd = box_path(trak, in, (const char *const[]){"mdia", "mdhd", NULL}, &mdhd_len);
    const uint8_t *stts = box_find(stbl, stbl_len, "stts", &stts_len), *stsc = box_find(stbl, stbl_len, "stsc", &stsc_len);
    const uint8_t *stsz = box_find(stbl, stbl_len, "stsz", &stsz_len), *stco = box_find(stbl, stbl_len, "stco", &stco_len);
    bool wide = !stco;
    if (wide) stco = box_find(stbl, stbl_len, "co64", &stco_len);
    if (!mdhd || mdhd_len < 24 || !stts || stts_len < 8 || !stsc || stsc_len < 8 || !stsz || stsz_len < 12 || !stco || stco_len < 8) return false;
    uint32_t scale = be32(mdhd + (mdhd[0] ? 20 : 12)), even = be32(stsz + 4), count = be32(stsz + 8), chunks = be32(stco + 4);
    uint32_t n_stts = be32(stts + 4), n_stsc = be32(stsc + 4);
    if (!scale || (!even && count > (stsz_len - 12) / 4) || chunks > (stco_len - 8) / (wide ? 8 : 4) || n_stts > (stts_len - 8) / 8 || n_stsc > (stsc_len - 8) / 12 || !n_stsc) return false;
    uint32_t sample = 0, run = 0, left = 0, each = 0, map = 0;
    uint64_t time = 0;
    for (uint32_t c = 0; c < chunks && sample < count; c++) {
        while (map + 1 < n_stsc && be32(stsc + 8 + (map + 1) * 12) <= c + 1) map++;
        uint64_t at = wide ? be64(stco + 8 + (size_t)c * 8) : be32(stco + 8 + (size_t)c * 4);
        for (uint32_t i = be32(stsc + 8 + map * 12 + 4); i && sample < count; i--, sample++) {
            uint32_t len = even ? even : be32(stsz + 12 + (size_t)sample * 4);
            while (!left && run < n_stts) { left = be32(stts + 8 + (size_t)run * 8); each = be32(stts + 12 + (size_t)run * 8); run++; }
            if (left) left--;
            if (at > p->size || len > p->size - at) { count = sample; break; }
            if (!packed_add(p, at, len, (uint64_t)((double)time * RATE / scale))) return false;
            at += len;
            time += each;
        }
    }
    uint64_t end = (uint64_t)((double)time * RATE / scale);
    p->scale = scale;
    p->till = time;
    // What the encoder put in front, and how much of the rest is the song. The length is in the movie's time.
    b = box_path(trak, in, (const char *const[]){"edts", "elst", NULL}, &elst_len);
    size_t whole;
    const uint8_t *file = box_find(p->data, p->size, "moov", &whole), *mvhd = box_find(file, whole, "mvhd", &n);
    if (b && elst_len >= 8 + (b[0] ? 20u : 12u) && be32(b + 4) == 1 && mvhd && n >= 24) {
        uint64_t length = b[0] ? be64(b + 8) : be32(b + 8), from = b[0] ? be64(b + 16) : be32(b + 12);
        uint32_t movie = be32(mvhd + (mvhd[0] ? 20 : 12));
        uint64_t start = (uint64_t)((double)from * RATE / scale), stop = movie ? start + (uint64_t)((double)length * RATE / movie) : 0;
        if (start < end && start < RATE) {
            p->start = start;
            p->from = from;
            if (stop > start && stop < end) end = stop;
            // The movie's clock is coarse. Less than a step of it short is not short.
            uint64_t whole = movie ? from + (uint64_t)((double)(length + 1) * scale / movie) : 0;
            if (whole > from && whole < time) p->till = whole;
        }
    }
    if (!p->n || end <= p->start) return false;
    p->frames = end - p->start;
    return aac_open(p);
}

static void packed_free(Packed *p) {
    if (!p) return;
    if (p->opus) opus_decoder_destroy(p->opus);
    if (p->aac) NeAACDecClose(p->aac);
    if (p->vorbis) stb_vorbis_close(p->vorbis);
    if (p->converts) ma_data_converter_uninit(&p->convert, NULL);
    dolby_close(p->dolby);
    free(p->alac);
    free(p->packets);
    free(p->data);
    free(p);
}

// Whether a file that starts so is one of these.
static bool is_packed(const uint8_t *b, size_t n) { return n >= 12 && (!memcmp(b, "OggS", 4) || !memcmp(b + 4, "ftyp", 4)); }

// Takes over `data`, also when it is no song this can play.
static Packed *packed_open(uint8_t *data, size_t size) {
    Packed *p = calloc(1, sizeof *p);
    if (!p) { free(data); return NULL; }
    p->data = data;
    p->size = size;
    if (memcmp(data, "OggS", 4)) { if (mp4_song(p)) return p; }
    else if (size > 48 && data[26] == 1 && !memcmp(data + 28, "\1vorbis", 7)) {
        p->vorbis = size < INT32_MAX ? stb_vorbis_open_memory(data, (int)size, NULL, NULL) : NULL;
        if (p->vorbis) {
            uint32_t rate = stb_vorbis_get_info(p->vorbis).sample_rate;
            p->frames = rate ? (uint64_t)((double)stb_vorbis_stream_length_in_samples(p->vorbis) * RATE / rate) : 0;
            if (p->frames) return p;
        }
    } else if (ogg_opus(p)) return p;
    packed_free(p);
    return NULL;
}

// Makes ready to turn `raw`, of so many channels at such a rate, into the player's sound.
static bool packed_shape(Packed *p, uint32_t rate, uint32_t channels) {
    if (!channels || channels > 8 || rate < 7000 || rate > 192000) return false;
    if (p->converts && p->rate == rate && p->channels == channels) return true;
    if (p->converts) ma_data_converter_uninit(&p->convert, NULL);
    ma_data_converter_config c = ma_data_converter_config_init(ma_format_f32, ma_format_f32, channels, 2, rate, RATE);
    p->converts = ma_data_converter_init(&c, NULL, &p->convert) == MA_SUCCESS;
    p->rate = rate;
    p->channels = channels;
    return p->converts;
}

// Decodes the next of it into `raw`, or, for Opus, right into `pcm`. False at the end.
static bool packed_step(Packed *p) {
    p->raw_at = p->raw_len = 0;
    if (p->vorbis) {
        stb_vorbis_info i = stb_vorbis_get_info(p->vorbis);
        if (!packed_shape(p, i.sample_rate, 2)) return false;
        int got = stb_vorbis_get_samples_float_interleaved(p->vorbis, 2, p->raw, PACKED_MOST * 2);
        p->raw_len = got > 0 ? (uint32_t)got : 0;
        return got > 0;
    }
    while (p->next < p->n) {
        Packet k = p->packets[p->next++];
        if (p->opus) {
            int got = opus_decode_float(p->opus, p->data + k.at, (opus_int32)k.len, p->pcm, OPUS_MOST, 0);
            if (got <= 0) continue;
            p->pcm_at = 0;
            p->pcm_len = (uint32_t)got;
            return true;
        }
        if (p->alac) {
            uint32_t frames = alac_decode(p->alac, p->data + k.at, k.len, p->raw);
            if (!frames || !packed_shape(p, p->alac->rate, p->alac->channels)) continue;
            p->raw_len = frames;
            return true;
        }
        if (p->dolby) {
            uint32_t rate, frames = dolby_decode(p->dolby, p->data + k.at, k.len, p->raw, &rate);
            if (!frames || !packed_shape(p, rate, 2)) continue;
            p->raw_len = frames;
            return true;
        }
        NeAACDecFrameInfo f;
        const float *pcm = NeAACDecDecode(p->aac, &f, p->data + k.at, k.len);
        if (f.error) { NeAACDecPostSeekReset(p->aac, -1); continue; }
        uint32_t frames = f.channels ? (uint32_t)(f.samples / f.channels) : 0;
        if (!pcm || !frames || frames > PACKED_MOST || !packed_shape(p, (uint32_t)f.samplerate, f.channels)) continue;
        memcpy(p->raw, pcm, f.samples * sizeof(float));
        p->raw_len = frames;
        return true;
    }
    return false;
}

// Up to `n` stereo frames. Fewer means the song is over.
static uint32_t packed_read(Packed *p, float *out, uint32_t n) {
    uint32_t done = 0;
    while (done < n) {
        if (p->pcm_at == p->pcm_len) {
            p->pcm_at = p->pcm_len = 0;
            if (p->raw_at == p->raw_len && !packed_step(p)) break;
            if (p->raw_at < p->raw_len) {
                ma_uint64 in = p->raw_len - p->raw_at, made = OPUS_MOST;
                if (ma_data_converter_process_pcm_frames(&p->convert, p->raw + p->raw_at * p->channels, &in, p->pcm, &made) != MA_SUCCESS || (!in && !made)) break;
                p->raw_at += (uint32_t)in;
                p->pcm_len = (uint32_t)made;
            }
        }
        uint32_t here = p->pcm_len - p->pcm_at;
        if (p->skip) {
            uint32_t over = p->skip < here ? (uint32_t)p->skip : here;
            p->skip -= over;
            p->pcm_at += over;
            continue;
        }
        if (here > n - done) here = n - done;
        memcpy(out + done * 2, p->pcm + p->pcm_at * 2, here * 2 * sizeof(float));
        p->pcm_at += here;
        done += here;
    }
    return done;
}

static void packed_seek(Packed *p, uint64_t frame) {
    if (frame > p->frames) frame = p->frames;
    p->pcm_at = p->pcm_len = p->raw_at = p->raw_len = 0;
    p->skip = 0;
    if (p->converts) ma_data_converter_reset(&p->convert);
    if (p->vorbis) {
        uint32_t rate = stb_vorbis_get_info(p->vorbis).sample_rate;
        if (!frame) stb_vorbis_seek_start(p->vorbis); else stb_vorbis_seek(p->vorbis, (unsigned)((double)frame * rate / RATE));
        return;
    }
    // A little early: the decoder needs a moment to settle.
    uint64_t to = frame + p->start, from = to > PREROLL ? to - PREROLL : 0;
    uint32_t low = 0, high = p->n;
    while (low + 1 < high) {
        uint32_t middle = (low + high) / 2;
        if (p->packets[middle].time <= from) low = middle; else high = middle;
    }
    p->next = low;
    p->skip = to - p->packets[low].time;
    if (p->opus) opus_decoder_ctl(p->opus, OPUS_RESET_STATE);
    // FAAD2 gives nothing for the first frame after a reset, so a fresh start is what keeps the time.
    else aac_open(p);
}
