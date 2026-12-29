// A live broadcast: AAC in MPEG transport stream pieces, a few seconds each, as it is in ADTS, or in fragments of an MP4.
// Pieces are decoded as they come, on the window's thread, into a minute's ring that the audio thread
// empties. Everything in them comes from the network, so every length is checked against what is there.
#include <neaacdec.h>
#include "locked.h"

enum { RING = RATE * 60, SETTLE = RATE * 2, MAX_ADTS = 8191 };

typedef struct {
    uint32_t id;
    NeAACDecHandle aac;
    bool open, resamples;
    bool framed;  // `aac` was opened with an MP4's settings, and takes frames without a header
    uint32_t rate, channels;
    ma_data_converter resampler;
    uint8_t *es;  // the sound out of one piece, and what the last one left over
    size_t es_len, es_cap;
    float *ring;  // RING stereo frames
    _Atomic uint64_t wrote, read;
    atomic_bool over;
    bool stalled;
} Live;

static bool es_add(Live *l, const uint8_t *p, size_t n) {
    if (l->es_len + n > l->es_cap) {
        size_t cap = (l->es_len + n) * 2;
        uint8_t *more = realloc(l->es, cap);
        if (!more) return false;
        l->es = more;
        l->es_cap = cap;
    }
    memcpy(l->es + l->es_len, p, n);
    l->es_len += n;
    return true;
}

// Takes the AAC out of a transport stream. False when there is none in it.
static bool demux(Live *l, const uint8_t *b, size_t len) {
    int pmt = -1, sound = -1;
    bool found = false;
    for (; len >= 188 && b[0] == 0x47; b += 188, len -= 188) {
        int pid = (b[1] & 0x1F) << 8 | b[2];
        bool first = b[1] & 0x40;
        size_t at = 4;
        if (b[3] & 0x20) at += 1 + (size_t)b[4];
        if (!(b[3] & 0x10) || at >= 188) continue;
        const uint8_t *p = b + at;
        size_t n = 188 - at;
        if (first && (pid == 0 || pid == pmt)) {
            // One of the two tables. YouTube's fit in a packet each.
            size_t skip = 1 + (size_t)p[0];
            if (skip + 12 > n) continue;
            p += skip;
            n -= skip;
            size_t end = 3 + ((size_t)(p[1] & 0x0F) << 8 | p[2]);
            if (end > n || end < 16) continue;
            end -= 4;  // the checksum
            if (pid == 0) {
                for (size_t i = 8; i + 4 <= end; i += 4) if (p[i] << 8 | p[i + 1]) { pmt = (p[i + 2] & 0x1F) << 8 | p[i + 3]; break; }
            } else {
                size_t i = 12 + ((size_t)(p[10] & 0x0F) << 8 | p[11]);
                for (; i + 5 <= end; i += 5 + ((size_t)(p[i + 3] & 0x0F) << 8 | p[i + 4]))
                    if (p[i] == 0x0F && sound < 0) sound = (p[i + 1] & 0x1F) << 8 | p[i + 2];
            }
        } else if (pid == sound) {
            if (first) {
                if (n < 9 || p[0] || p[1] || p[2] != 1 || 9 + (size_t)p[8] > n) continue;
                n -= 9 + (size_t)p[8];
                p += 9 + p[8];
            }
            if (!es_add(l, p, n)) return false;
            found = true;
        }
    }
    return found;
}

static bool ring_put(Live *l, const float *pcm, uint64_t frames) {
    uint64_t at = atomic_load(&l->wrote);
    if (frames > RING - (at - atomic_load(&l->read))) return false;
    for (uint64_t i = 0; i < frames; i++, at++) memcpy(l->ring + at % RING * 2, pcm + i * 2, 2 * sizeof(float));
    atomic_store(&l->wrote, at);
    return true;
}

static bool decoded(Live *l, const float *pcm, const NeAACDecFrameInfo *f) {
    if (!f->channels || f->channels > 8 || f->samplerate < 7000 || f->samplerate > 96000) return true;
    if (!l->resamples || l->rate != f->samplerate || l->channels != f->channels) {
        if (l->resamples) ma_data_converter_uninit(&l->resampler, NULL);
        ma_data_converter_config c = ma_data_converter_config_init(ma_format_f32, ma_format_f32, f->channels, 2, (ma_uint32)f->samplerate, RATE);
        l->resamples = ma_data_converter_init(&c, NULL, &l->resampler) == MA_SUCCESS;
        if (!l->resamples) return false;
        l->rate = (uint32_t)f->samplerate;
        l->channels = f->channels;
    }
    float out[1024 * 2];
    ma_uint64 left = f->samples / f->channels;
    while (left) {
        ma_uint64 in = left, n = 1024;
        if (ma_data_converter_process_pcm_frames(&l->resampler, pcm, &in, out, &n) != MA_SUCCESS || (!in && !n)) return false;
        if (!ring_put(l, out, n)) return false;
        pcm += in * f->channels;
        left -= in;
    }
    return true;
}

// Decodes one frame. False when there is no more room.
static bool live_frame(Live *l, uint8_t *p, size_t n, bool *any) {
    NeAACDecFrameInfo f;
    const float *pcm = NeAACDecDecode(l->aac, &f, p, (unsigned long)n);
    if (f.error) {
        // It can't go on from some errors by itself.
        NeAACDecPostSeekReset(l->aac, -1);
        return true;
    }
    *any = true;
    return !pcm || !f.samples || decoded(l, pcm, &f);
}

static bool live_decoder(Live *l) {
    if (l->aac) NeAACDecClose(l->aac);
    l->open = l->framed = false;
    l->aac = NeAACDecOpen();
    if (!l->aac) return false;
    NeAACDecConfigurationPtr c = NeAACDecGetCurrentConfiguration(l->aac);
    c->outputFormat = FAAD_FMT_FLOAT;
    c->downMatrix = 1;
    NeAACDecSetConfiguration(l->aac, c);
    return true;
}

// The frames of one `moof`'s track, whose sound starts at `data` when it does not say where itself.
static bool mp4_frames(Live *l, const uint8_t *moof, const uint8_t *traf, size_t len, const uint8_t *end, bool *any) {
    size_t n;
    const uint8_t *tfhd = box_find(traf, len, "tfhd", &n);
    if (!tfhd || n < 8) return true;
    uint32_t flags = be32(tfhd) & 0xFFFFFF, even = 0;
    size_t skip = 8 + (flags & 1 ? 8u : 0) + (flags & 2 ? 4u : 0) + (flags & 8 ? 4u : 0);
    if (flags & 0x10) {
        if (skip + 4 > n) return true;
        even = be32(tfhd + skip);
    }
    const uint8_t *run = traf, *p = NULL;
    size_t left = len;
    while ((run = box_find(run, left, "trun", &n))) {
        left = len - (size_t)(run + n - traf);
        if (n < 8) return true;
        flags = be32(run) & 0xFFFFFF;
        uint32_t count = be32(run + 4);
        size_t at = 8, each = (flags & 0x100 ? 4u : 0) + (flags & 0x200 ? 4u : 0) + (flags & 0x400 ? 4u : 0) + (flags & 0x800 ? 4u : 0);
        if (flags & 1) {
            if (at + 4 > n) return true;
            uint32_t offset = be32(run + at);
            if (offset > (size_t)(end - moof)) return true;
            p = moof + offset;
            at += 4;
        }
        if (flags & 4) at += 4;
        if (!p || at > n || (each && count > (n - at) / each) || (!(flags & 0x200) && !even)) return true;
        for (uint32_t i = 0; i < count; i++, at += each) {
            size_t size = flags & 0x200 ? be32(run + at + (flags & 0x100 ? 4 : 0)) : even;
            if (!size || size > (size_t)(end - p)) return true;
            // FAAD2 only reads it, but asks for it as if it might not.
            if (!live_frame(l, (uint8_t *)p, size, any)) return false;
            p += size;
        }
        run += n;
    }
    return true;
}

// Takes in a fragment of an MP4, or the settings that come before the first.
static bool live_mp4(Live *l, const uint8_t *b, size_t len) {
    size_t n;
    bool any = false;
    const uint8_t *config = mp4_config(b, len, &n), *end = b + len;
    if (config) {
        unsigned long rate;
        unsigned char channels;
        if (!live_decoder(l) || NeAACDecInit2(l->aac, (uint8_t *)config, (unsigned long)n, &rate, &channels) < 0) return false;
        l->open = l->framed = any = true;
    }
    if (!l->framed) return false;
    const uint8_t *moof;
    while ((moof = box_find(b, (size_t)(end - b), "moof", &n))) {
        size_t in = 0;
        const uint8_t *traf = box_find(moof, n, "traf", &in);
        // Offsets count from the box's own start, eight bytes before what is in it.
        if (traf && !mp4_frames(l, moof - 8, traf, in, end, &any)) break;
        b = moof + n;
    }
    return any;
}

// Takes in one piece. False when there was nothing in it to play.
static bool live_feed(Live *l, const uint8_t *b, size_t len) {
    if (is_mp4(b, len)) return live_mp4(l, b, len);
    if (l->framed && !live_decoder(l)) return false;
    // Sound that is not in a transport stream has a tag in front with the time.
    if (len >= 10 && !memcmp(b, "ID3", 3)) {
        size_t tag = 10 + ((size_t)(b[6] & 127) << 21 | (size_t)(b[7] & 127) << 14 | (size_t)(b[8] & 127) << 7 | (b[9] & 127));
        if (tag > len) return false;
        b += tag;
        len -= tag;
    }
    if (len < 7) return false;
    if (b[0] == 0x47 ? !demux(l, b, len) : b[0] != 0xFF || (b[1] & 0xF6) != 0xF0 || !es_add(l, b, len)) return false;
    size_t at = 0;
    bool any = false;
    while (l->es_len - at >= 7) {
        uint8_t *p = l->es + at;
        size_t n = (size_t)(p[3] & 3) << 11 | (size_t)p[4] << 3 | p[5] >> 5;
        if (p[0] != 0xFF || (p[1] & 0xF6) != 0xF0 || n < 8) { at++; continue; }
        if (n > l->es_len - at) break;
        if (!l->open) {
            unsigned long rate;
            unsigned char channels;
            if (NeAACDecInit(l->aac, p, (unsigned long)n, &rate, &channels) < 0) { at += n; continue; }
            l->open = true;
        }
        at += n;
        if (!live_frame(l, p, n, &any)) break;
    }
    // What is left is the start of a frame, or nothing.
    size_t left = l->es_len - at > MAX_ADTS ? 0 : l->es_len - at;
    memmove(l->es, l->es + l->es_len - left, left);
    l->es_len = left;
    return any;
}

static uint64_t live_here(const Live *l) { return atomic_load(&l->wrote) - atomic_load(&l->read); }

// Up to `n` stereo frames. After running dry it waits for a little more than the next moment.
static uint32_t live_read(Live *l, float *out, uint32_t n) {
    uint64_t here = live_here(l), at = atomic_load(&l->read);
    bool over = atomic_load(&l->over);
    if (l->stalled && here < SETTLE && !over) return 0;
    if (n > here) n = (uint32_t)here;
    for (uint32_t i = 0; i < n; i++, at++) memcpy(out + i * 2, l->ring + at % RING * 2, 2 * sizeof(float));
    atomic_store(&l->read, at);
    l->stalled = n == here && !over;
    return n;
}

static void live_free(Live *l) {
    if (!l) return;
    if (l->aac) NeAACDecClose(l->aac);
    if (l->resamples) ma_data_converter_uninit(&l->resampler, NULL);
    free(l->es);
    free(l->ring);
    free(l);
}

static Live *live_new(void) {
    Live *l = calloc(1, sizeof *l);
    if (!l) return NULL;
    l->ring = malloc((size_t)RING * 2 * sizeof(float));
    if (!l->ring || !live_decoder(l)) { live_free(l); return NULL; }
    return l;
}
