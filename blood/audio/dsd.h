// Songs of single bits: DSD, in a DSF or a DFF, also packed as SACDs have it (DST). miniaudio takes this for one more
// decoder, so to the rest of the player such a file is one at 176.4 kHz. Ported from `playback/dsd/` and
// `cpp/dsd/dsd_decimator.cpp`.
//
// One long low-pass turns the bits into sound, worked out once for every sample that comes out. Bits come eight at a time,
// so what each half byte adds is looked up.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wsign-compare"
// stb_vorbis has one of that name.
#define get_bits dst_get_bits
#include "vendor/dst/decoder.c"
#undef get_bits
#undef get_bits1
#pragma GCC diagnostic pop

enum { DSD_OUT = 176400, DSD_BLOCK = 4096, DST_BYTES = 4704, DST_MOST = 1 << 20, DSD_CHUNKS = 4096 };
typedef struct { uint64_t at; uint32_t len; } DstPiece;
typedef struct {
    ma_data_source_base base;
    ma_read_proc read;
    ma_seek_proc seek;
    void *file;
    bool dsf, low_first;      // blocks for each side, and the first bit lowest in its byte
    uint32_t sides, step;     // bits that make one sample
    uint64_t bits, from, bytes;  // of one side, and where the first are; `bytes` of one side
    uint64_t frames, frame;   // how many come out, and the next
    // What was read last: bytes `here_at` to `here_at + here_len` of each side, side by side.
    uint8_t here[DST_BYTES * 2];
    uint64_t here_at;
    uint32_t here_len;
    DstPiece *pieces;         // of a packed one, 75 a second
    uint32_t n_pieces;
    dst_decoder_t *dst;
    uint8_t *packed;
    // The filter. The last `groups` bytes of each side end at `at` + `groups`, and are kept twice, to lie in one row.
    uint32_t groups, at, full;
    uint64_t taken;           // bytes of a side that went in
    float *share;             // what each half byte adds: 32 for each group
    uint8_t *kept[2], *valid; // the bytes, and how many bits of each are real
} Dsd;

static bool dsd_at(Dsd *d, uint64_t at, void *out, size_t n) {
    size_t got = 0;
    return at <= INT64_MAX && d->seek(d->file, (ma_int64)at, ma_seek_origin_start) == MA_SUCCESS && d->read(d->file, out, n, &got) == MA_SUCCESS && got == n;
}
static uint32_t dsd_be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint64_t dsd_be64(const uint8_t *p) { return (uint64_t)dsd_be32(p) << 32 | dsd_be32(p + 4); }
static uint32_t dsd_le32(const uint8_t *p) { return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0]; }
static uint64_t dsd_le64(const uint8_t *p) { return (uint64_t)dsd_le32(p + 4) << 32 | dsd_le32(p); }

static void dsd_free(Dsd *d) {
    if (!d) return;
    dst_decoder_close(d->dst);
    free(d->pieces);
    free(d->packed);
    free(d->share);
    free(d->kept[0]);
    free(d->kept[1]);
    free(d->valid);
    free(d);
}

static bool dsd_dsf(Dsd *d) {
    uint8_t b[92];
    if (!dsd_at(d, 0, b, sizeof b) || memcmp(b + 28, "fmt ", 4) || dsd_le32(b + 40) != 1 || dsd_le32(b + 44)) return false;
    uint64_t fmt = dsd_le64(b + 32);
    uint32_t rate = dsd_le32(b + 56), how = dsd_le32(b + 60);
    d->dsf = true;
    d->sides = dsd_le32(b + 52);
    d->low_first = how == 1;
    d->bits = dsd_le64(b + 64);
    if ((how != 1 && how != 8) || dsd_le32(b + 72) != DSD_BLOCK || fmt < 52 || fmt > 4096 || !d->sides || d->sides > 2) return false;
    uint8_t data[12];
    if (!dsd_at(d, 28 + fmt, data, 12) || memcmp(data, "data", 4) || dsd_le64(data + 4) < 12) return false;
    d->from = 28 + fmt + 12;
    // One that was cut short plays as far as it goes.
    uint64_t here = (dsd_le64(data + 4) - 12) / d->sides / DSD_BLOCK * DSD_BLOCK;
    if (d->bits > here * 8) d->bits = here * 8;
    d->step = rate / DSD_OUT;
    return rate == d->step * DSD_OUT;
}

// Where the pieces of a packed one are, from its own list if it has a good one, or one by one.
static bool dsd_pieces(Dsd *d, uint64_t from, uint64_t to, uint64_t list, uint64_t list_len) {
    uint8_t b[18];
    if (to < from + 18 || !dsd_at(d, from, b, 18) || memcmp(b, "FRTE", 4) || dsd_be64(b + 4) != 6 || (b[16] << 8 | b[17]) != 75) return false;
    uint32_t count = dsd_be32(b + 12), n = 0;
    if (!count || count > 1000000 || !(d->pieces = calloc(count, sizeof *d->pieces))) return false;
    if (list && list_len == (uint64_t)count * 12) {
        uint8_t *all = malloc(list_len), head[12];
        bool good = all && dsd_at(d, list, all, list_len);
        for (; good && n < count; n++) {
            DstPiece p = { dsd_be64(all + (size_t)n * 12), dsd_be32(all + (size_t)n * 12 + 8) };
            good = p.at >= from + 30 && p.len >= 2 && p.len <= DST_MOST && p.at <= to - p.len;
            // The first and the last are looked at.
            if (good && (!n || n + 1 == count)) good = dsd_at(d, p.at - 12, head, 12) && !memcmp(head, "DSTF", 4) && dsd_be64(head + 4) == p.len;
            d->pieces[n] = p;
        }
        free(all);
        if (!good) n = 0;
    }
    for (uint64_t at = from + 18; !d->n_pieces && n < count && at + 12 <= to;) {
        if (!dsd_at(d, at, b, 12)) break;
        uint64_t len = dsd_be64(b + 4);
        if (len > to - at - 12) break;
        if (!memcmp(b, "DSTF", 4)) {
            if (len < 2 || len > DST_MOST) break;
            d->pieces[n++] = (DstPiece){ at + 12, (uint32_t)len };
        }
        at += 12 + len + (len & 1);
    }
    d->n_pieces = n;
    d->bits = (uint64_t)n * DST_BYTES * 8;
    d->packed = malloc(DST_MOST);
    return n && d->packed && !dst_decoder_init(&d->dst, (int)d->sides, 2822400);
}

static bool dsd_dff(Dsd *d) {
    uint8_t b[16];
    if (!dsd_at(d, 0, b, 16) || memcmp(b + 12, "DSD ", 4)) return false;
    uint64_t end = dsd_be64(b + 4), at = 16, data = 0, data_len = 0, list = 0, list_len = 0;
    if (end > INT64_MAX - 12) return false;
    end += 12;
    uint32_t rate = 0;
    bool packed = false, known = false;
    for (int i = 0; i < DSD_CHUNKS && at + 12 <= end; i++) {
        if (!dsd_at(d, at, b, 12)) break;
        uint64_t len = dsd_be64(b + 4), in = at + 12;
        bool sound = !memcmp(b, "DSD ", 4) || !memcmp(b, "DST ", 4);
        if (len > end - in) { if (!sound) break; len = end - in; }
        if (!memcmp(b, "PROP", 4) && len >= 4) {
            for (uint64_t p = in + 4; p + 12 <= in + len;) {
                uint8_t h[14];
                if (!dsd_at(d, p, h, 12)) return false;
                uint64_t n = dsd_be64(h + 4);
                if (n > in + len - p - 12) return false;
                uint8_t v[4];
                if (!memcmp(h, "FS  ", 4) && n == 4) { if (!dsd_at(d, p + 12, v, 4)) return false; rate = dsd_be32(v); }
                if (!memcmp(h, "CHNL", 4) && n >= 2) { if (!dsd_at(d, p + 12, v, 2)) return false; d->sides = (uint32_t)(v[0] << 8 | v[1]); }
                if (!memcmp(h, "CMPR", 4) && n >= 4) {
                    if (!dsd_at(d, p + 12, v, 4)) return false;
                    packed = !memcmp(v, "DST ", 4);
                    known = packed || !memcmp(v, "DSD ", 4);
                }
                p += 12 + n + (n & 1);
            }
        } else if (sound && !data) { data = in; data_len = len; }
        else if (!memcmp(b, "DSTI", 4)) { list = in; list_len = len; }
        at = in + len + (len & 1);
    }
    if (!data || !known || !d->sides || d->sides > 2) return false;
    d->step = rate / DSD_OUT;
    d->from = data;
    d->bits = data_len / d->sides * 8;
    if (rate != d->step * DSD_OUT) return false;
    return !packed || (rate == 2822400 && dsd_pieces(d, data, data + data_len, list, list_len));
}

static bool dsd_filter(Dsd *d) {
    const uint32_t taps = d->step * 32;
    const double pi = 3.14159265358979323846, cutoff = 48000.0 / ((double)d->step * DSD_OUT);
    d->groups = taps / 8;
    double *k = malloc(taps * sizeof *k), sum = 0;
    d->share = malloc(d->groups * 32 * sizeof(float));
    d->valid = calloc(d->groups * 2, 1);
    for (uint32_t s = 0; s < d->sides; s++) d->kept[s] = calloc(d->groups * 2, 1);
    bool ok = k && d->share && d->valid && d->kept[0] && (d->sides == 1 || d->kept[1]);
    for (uint32_t i = 0; ok && i < taps; i++) {
        double x = i - (taps - 1) / 2.0, w = 0.42 - 0.5 * cos(2 * pi * i / (taps - 1)) + 0.08 * cos(4 * pi * i / (taps - 1));
        sum += k[i] = sin(2 * pi * cutoff * x) / (pi * x) * w;
    }
    // Reversed over the groups, as the row runs from the oldest byte to the newest.
    for (uint32_t g = 0; ok && g < d->groups; g++) for (int half = 0; half < 2; half++) for (int v = 0; v < 16; v++) {
        double all = 0;
        for (int b = 0; b < 4; b++) all += k[(d->groups - 1 - g) * 8 + (uint32_t)(half * 4 + b)] / sum * (v & 1 << b ? 1 : -1);
        d->share[g * 32 + (uint32_t)(half * 16 + v)] = (float)all;
    }
    free(k);
    return ok;
}

static uint8_t dsd_turned(uint8_t v) {
    v = (uint8_t)((v & 0x55) << 1 | (v >> 1 & 0x55));
    v = (uint8_t)((v & 0x33) << 2 | (v >> 2 & 0x33));
    return (uint8_t)(v << 4 | v >> 4);
}

// Reads the piece that byte `at` of each side is in. False where the file is over or broken.
static bool dsd_fetch(Dsd *d, uint64_t at) {
    d->here_len = 0;
    if (d->pieces) {
        uint64_t i = at / DST_BYTES;
        if (i >= d->n_pieces) return false;
        DstPiece p = d->pieces[i];
        int made = (int)sizeof d->here;
        // A broken piece is silence: as many ones as zeros.
        if (!dsd_at(d, p.at, d->packed, p.len) || dst_decoder_decode(d->dst, d->packed, (int)p.len, d->here, &made)) memset(d->here, 0x69, sizeof d->here);
        d->here_at = i * DST_BYTES;
        d->here_len = DST_BYTES;
        return true;
    }
    uint8_t raw[DSD_BLOCK * 2];
    uint64_t start = at / DSD_BLOCK * DSD_BLOCK;
    uint32_t n = d->dsf || d->bytes - start > DSD_BLOCK ? DSD_BLOCK : (uint32_t)(d->bytes - start);
    if (!dsd_at(d, d->from + start * d->sides, raw, (size_t)n * d->sides)) return false;
    for (uint32_t i = 0; i < n; i++) for (uint32_t s = 0; s < d->sides; s++) {
        uint8_t v = raw[d->dsf ? s * DSD_BLOCK + i : i * d->sides + s];
        d->here[i * d->sides + s] = d->low_first ? dsd_turned(v) : v;
    }
    d->here_at = start;
    d->here_len = n;
    return true;
}

// Puts the next byte of each side into the filter, or nothing where the song is over.
static void dsd_push(Dsd *d) {
    uint32_t real = 0;
    const uint8_t *b = NULL;
    if (d->taken < d->bytes) {
        if (d->taken >= d->here_at && d->taken < d->here_at + d->here_len) real = 8;
        else if (dsd_fetch(d, d->taken)) real = 8;
        if (real) {
            b = d->here + (d->taken - d->here_at) * d->sides;
            if (d->bits - d->taken * 8 < 8) real = (uint32_t)(d->bits - d->taken * 8);
        }
    }
    if (d->valid[d->at] == 8) d->full--;
    if (real == 8) d->full++;
    d->valid[d->at] = d->valid[d->at + d->groups] = (uint8_t)real;
    for (uint32_t s = 0; s < d->sides; s++) d->kept[s][d->at] = d->kept[s][d->at + d->groups] = b ? b[s] : 0;
    if (++d->at == d->groups) d->at = 0;
    d->taken++;
}

static float dsd_sum(const Dsd *d, const uint8_t *row) {
    // Four at once, for processors that add several.
    float a = 0, b = 0, c = 0, e = 0;
    const float *t = d->share;
    for (uint32_t g = 0; g < d->groups; g += 2, t += 64) {
        a += t[row[g] & 15];
        b += t[16 + (row[g] >> 4)];
        c += t[32 + (row[g + 1] & 15)];
        e += t[48 + (row[g + 1] >> 4)];
    }
    return a + b + (c + e);
}

// Near the ends some bits are not of the song: what they would add is left out.
static float dsd_sum_part(const Dsd *d, const uint8_t *row, const uint8_t *valid) {
    double all = 0;
    for (uint32_t g = 0; g < d->groups; g++) {
        const float *t = d->share + g * 32;
        for (uint32_t b = 8 - valid[g]; b < 8; b++) {
            // What one bit adds is half of what changes with it.
            const float *half = t + (b < 4 ? 0 : 16);
            float one = (half[1 << (b & 3)] - half[0]) / 2;
            all += row[g] & 1 << b ? one : -one;
        }
    }
    return (float)all;
}

static ma_result dsd_read(ma_data_source *source, void *out, ma_uint64 n, ma_uint64 *got) {
    Dsd *d = source;
    float *to = out;
    ma_uint64 done = 0;
    for (; done < n && d->frame < d->frames; done++, d->frame++) {
        while (d->taken * 8 < d->frame * d->step + d->groups * 4) dsd_push(d);
        for (uint32_t s = 0; s < d->sides; s++) {
            const uint8_t *row = d->kept[s] + d->at;
            float v = d->full == d->groups ? dsd_sum(d, row) : dsd_sum_part(d, row, d->valid + d->at);
            if (to) *to++ = v;
        }
    }
    if (got) *got = done;
    return done ? MA_SUCCESS : MA_AT_END;
}

static ma_result dsd_seek(ma_data_source *source, ma_uint64 frame) {
    Dsd *d = source;
    d->frame = frame < d->frames ? frame : d->frames;
    memset(d->valid, 0, d->groups * 2);
    d->full = d->at = 0;
    // The filter reaches that far back.
    uint64_t bit = d->frame * d->step, back = (uint64_t)d->groups * 4;
    d->taken = bit > back ? (bit - back) / 8 : 0;
    return MA_SUCCESS;
}
static ma_result dsd_format(ma_data_source *source, ma_format *format, ma_uint32 *channels, ma_uint32 *rate, ma_channel *map, size_t cap) {
    Dsd *d = source;
    if (format) *format = ma_format_f32;
    if (channels) *channels = d->sides;
    if (rate) *rate = DSD_OUT;
    if (map) ma_channel_map_init_standard(ma_standard_channel_map_default, map, cap, d->sides);
    return MA_SUCCESS;
}
static ma_result dsd_cursor(ma_data_source *source, ma_uint64 *at) { *at = ((Dsd *)source)->frame; return MA_SUCCESS; }
static ma_result dsd_length(ma_data_source *source, ma_uint64 *n) { *n = ((Dsd *)source)->frames; return MA_SUCCESS; }

static ma_result dsd_init(void *user, ma_read_proc read, ma_seek_proc seek, ma_tell_proc tell, void *file,
    const ma_decoding_backend_config *config, const ma_allocation_callbacks *memory, ma_data_source **out) {
    (void)user; (void)tell; (void)config; (void)memory;
    static ma_data_source_vtable table = { dsd_read, dsd_seek, dsd_format, dsd_cursor, dsd_length, NULL, 0 };
    Dsd *d = calloc(1, sizeof *d);
    if (!d) return MA_OUT_OF_MEMORY;
    *d = (Dsd){ .read = read, .seek = seek, .file = file };
    uint8_t head[4];
    bool ok = dsd_at(d, 0, head, 4) && (!memcmp(head, "DSD ", 4) ? dsd_dsf(d) : !memcmp(head, "FRM8", 4) && dsd_dff(d));
    // DSD64 to DSD1024.
    ok = ok && d->bits && d->step >= 16 && d->step <= 256 && !(d->step & (d->step - 1)) && d->bits <= (uint64_t)d->step * DSD_OUT * 86400;
    if (ok) {
        d->bytes = (d->bits + 7) / 8;
        d->frames = (d->bits + d->step - 1) / d->step;
        ma_data_source_config c = ma_data_source_config_init();
        c.vtable = &table;
        ok = dsd_filter(d) && ma_data_source_init(&c, &d->base) == MA_SUCCESS;
    }
    if (!ok) { dsd_free(d); return MA_INVALID_FILE; }
    *out = d;
    return MA_SUCCESS;
}
static void dsd_uninit(void *user, ma_data_source *source, const ma_allocation_callbacks *memory) {
    (void)user; (void)memory;
    ma_data_source_uninit(source);
    dsd_free(source);
}

// Has `c` read these files too.
static void with_dsd(ma_decoder_config *c) {
    static ma_decoding_backend_vtable one = { dsd_init, NULL, NULL, NULL, dsd_uninit };
    static ma_decoding_backend_vtable *all[] = { &one };
    c->ppCustomBackendVTables = all;
    c->customBackendCount = 1;
}
