// A song that is still arriving: a WebM file of Opus, held in memory and filled in part by part, in
// whatever order the listener needs it. Everything in it comes from the network, so every length is
// checked against what is there.
#include <opus.h>
#include <stdatomic.h>

enum { PART = 512 * 1024, AHEAD = 16, MAX_CUES = 20000, OPUS_MOST = 5760, PREROLL = 3840 };
// Some three hours at the best quality. The memory is only taken up as parts arrive.
#define MAX_STREAM ((size_t)256 << 20)

typedef struct { uint64_t time; size_t at; } Cue;

typedef struct {
    uint32_t id;
    atomic_int *users;  // the player, and whoever is studying the song
    uint8_t *data;
    size_t size;
    atomic_bool *have;  // a flag for each part
    // Read once, from the front of the file.
    bool open;
    double seconds;
    uint64_t scale;  // nanoseconds to one step of the file's clock
    size_t segment, first;
    Cue *cues;
    size_t n_cues;
    uint32_t delay;  // frames the encoder put in front
    // Where reading is.
    OpusDecoder *opus;
    size_t at;
    uint64_t cluster;  // in the file's clock
    uint64_t target;   // frames before this one are passed over
    float pcm[OPUS_MOST * 2];
    int pcm_at, pcm_len;
    bool stalled;
} Stream;

typedef struct { uint32_t id; uint64_t len; size_t body; bool endless; } Element;
enum { GOT, LATER, OVER };  // read; not here yet; nothing more to read

// Whether the `n` bytes at `at` have arrived.
static int stream_has(const Stream *s, size_t at, size_t n) {
    if (at > s->size || n > s->size - at) return OVER;
    if (!n) return GOT;
    for (size_t p = at / PART; p <= (at + n - 1) / PART; p++) if (!atomic_load(&s->have[p])) return LATER;
    return GOT;
}

static uint64_t be_bytes(const uint8_t *p, size_t n) {
    uint64_t v = 0;
    while (n--) v = v << 8 | *p++;
    return v;
}

static int read_element(const Stream *s, size_t at, Element *e) {
    int r = stream_has(s, at, 1);
    if (r != GOT) return r;
    int n = s->data[at] ? __builtin_clz(s->data[at]) - 23 : 9;
    if (n > 4) return OVER;
    if ((r = stream_has(s, at, (size_t)n + 1)) != GOT) return r;
    e->id = (uint32_t)be_bytes(s->data + at, (size_t)n);
    at += (size_t)n;
    int m = s->data[at] ? __builtin_clz(s->data[at]) - 23 : 9;
    if (m > 8) return OVER;
    if ((r = stream_has(s, at, (size_t)m)) != GOT) return r;
    uint64_t all = (1ull << (7 * m)) - 1;
    e->len = be_bytes(s->data + at, (size_t)m) & all;
    e->endless = e->len == all;
    e->body = at + (size_t)m;
    if (!e->endless && e->len > s->size - e->body) return OVER;
    return GOT;
}

enum {
    EBML = 0x1A45DFA3, SEGMENT = 0x18538067, INFO = 0x1549A966, SCALE = 0x2AD7B1, DURATION = 0x4489,
    TRACKS = 0x1654AE6B, TRACK = 0xAE, CODEC = 0x86, CODEC_PRIVATE = 0x63A2,
    CUES = 0x1C53BB6B, CUE = 0xBB, CUE_TIME = 0xB3, CUE_PLACES = 0xB7, CUE_PLACE = 0xF1,
    CLUSTER = 0x1F43B675, CLUSTER_TIME = 0xE7, BLOCK_GROUP = 0xA0, BLOCK = 0xA1, SIMPLE_BLOCK = 0xA3,
};

// Reads what the elements inside [at, end) say about the whole song.
static void read_head(Stream *s, size_t at, size_t end, double *duration, bool *is_opus) {
    Element e;
    while (at < end && read_element(s, at, &e) == GOT && !e.endless && e.len <= end - e.body) {
        const uint8_t *p = s->data + e.body;
        size_t n = (size_t)e.len;
        switch (e.id) {
        case SCALE: if (n && n <= 8) s->scale = be_bytes(p, n); break;
        case DURATION: {
            uint64_t raw = n == 4 || n == 8 ? be_bytes(p, n) : 0;
            uint32_t low = (uint32_t)raw;
            float f;
            memcpy(&f, &low, 4);
            if (n == 4) *duration = f; else memcpy(duration, &raw, 8);
            break;
        }
        case TRACK: case CUE_PLACES: read_head(s, e.body, e.body + n, duration, is_opus); break;
        case CODEC: *is_opus = n >= 6 && !memcmp(p, "A_OPUS", 6); break;
        // "OpusHead", version, channels, and the delay, low byte first.
        case CODEC_PRIVATE: if (n >= 12 && !memcmp(p, "OpusHead", 8)) s->delay = (uint32_t)(p[10] | p[11] << 8); break;
        case CUE:
            if (s->n_cues < MAX_CUES) {
                s->cues[s->n_cues] = (Cue){ 0, 0 };
                read_head(s, e.body, e.body + n, duration, is_opus);
                if (s->cues[s->n_cues].at) s->n_cues++;
            }
            break;
        case CUE_TIME: if (n && n <= 8 && s->n_cues < MAX_CUES) s->cues[s->n_cues].time = be_bytes(p, n); break;
        case CUE_PLACE:
            if (n && n <= 8 && s->n_cues < MAX_CUES) {
                uint64_t to = be_bytes(p, n);
                s->cues[s->n_cues].at = to < s->size - s->segment ? s->segment + (size_t)to : 0;
            }
            break;
        }
        at = e.body + n;
    }
}

// Reads the front of the file, up to the first sound. OVER when it is not a song this can play.
static int stream_open(Stream *s) {
    if (s->open) return GOT;
    Element e;
    double duration = 0;
    bool is_opus = false;
    size_t at = 0;
    s->n_cues = 0;
    s->scale = 1000000;
    for (;;) {
        int r = read_element(s, at, &e);
        if (r != GOT) return r;
        if (at == 0 && e.id != EBML) return OVER;
        if (e.id == CLUSTER) break;
        if (e.id == SEGMENT) { s->segment = at = e.body; continue; }
        if (e.endless) return OVER;
        if (e.id == INFO || e.id == TRACKS || e.id == CUES) {
            if ((r = stream_has(s, e.body, (size_t)e.len)) != GOT) return r;
            read_head(s, e.body, e.body + (size_t)e.len, &duration, &is_opus);
        }
        at = e.body + (size_t)e.len;
    }
    s->seconds = duration * (double)s->scale / 1e9;
    if (!is_opus || !s->segment || !s->scale || !(s->seconds > 0) || s->seconds > 1e6) return OVER;
    int error;
    s->opus = opus_decoder_create(RATE, 2, &error);
    if (!s->opus) return OVER;
    s->first = s->at = at;
    s->open = true;
    return GOT;
}

// The frame a time in the file's clock falls on.
static int64_t stream_frame(const Stream *s, uint64_t time) {
    return (int64_t)((double)time * (double)s->scale * RATE / 1e9 + 0.5) - (int64_t)s->delay;
}

// Decodes from `frame` on. The place is looked up when its part is there.
static void stream_seek(Stream *s, uint64_t frame) {
    s->at = s->first;
    for (size_t i = 0; i < s->n_cues; i++) {
        // A little early: the decoder needs a moment to settle.
        if (stream_frame(s, s->cues[i].time) + PREROLL > (int64_t)frame) break;
        if (s->cues[i].at >= s->first) s->at = s->cues[i].at;
    }
    s->cluster = 0;
    s->target = frame;
    s->pcm_at = s->pcm_len = 0;
    s->stalled = false;
    opus_decoder_ctl(s->opus, OPUS_RESET_STATE);
}

// Decodes the next packet that has any sound wanted into `pcm`.
static int stream_step(Stream *s) {
    for (;;) {
        Element e;
        int r = read_element(s, s->at, &e);
        if (r != GOT) return r;
        if (e.id == CLUSTER || e.id == BLOCK_GROUP || e.id == SEGMENT) { s->at = e.body; continue; }
        if (e.endless) return OVER;
        size_t n = (size_t)e.len;
        if (e.id == CLUSTER_TIME && n <= 8) {
            if ((r = stream_has(s, e.body, n)) != GOT) return r;
            s->cluster = be_bytes(s->data + e.body, n);
        }
        if ((e.id != BLOCK && e.id != SIMPLE_BLOCK) || n < 5) { s->at = e.body + n; continue; }
        if ((r = stream_has(s, e.body, n)) != GOT) return r;
        const uint8_t *p = s->data + e.body;
        s->at = e.body + n;
        // One track and one packet to a block: a one-byte track number, the time, and no lacing.
        if (!(p[0] & 0x80) || p[3] & 6) continue;
        int64_t time = (int64_t)s->cluster + (int16_t)(p[1] << 8 | p[2]);
        int64_t from = stream_frame(s, time < 0 ? 0 : (uint64_t)time);
        int frames = opus_packet_get_nb_samples(p + 4, (opus_int32)(n - 4), RATE);
        if (frames <= 0 || frames > OPUS_MOST || from + frames + PREROLL <= (int64_t)s->target) continue;
        int got = opus_decode_float(s->opus, p + 4, (opus_int32)(n - 4), s->pcm, OPUS_MOST, 0);
        if (got <= 0 || from + got <= (int64_t)s->target) continue;
        // The file's clock is coarse, so once under way it is only the packets that count.
        s->pcm_at = s->target && from < (int64_t)s->target ? (int)((int64_t)s->target - from) : from < 0 ? (int)-from : 0;
        s->pcm_len = got;
        s->target = 0;
        if (s->pcm_at < got) return GOT;
    }
}

// Up to `n` stereo frames. Fewer means the song is over, or, when `stalled`, that the rest is on its way.
static uint32_t stream_read(Stream *s, float *out, uint32_t n) {
    uint32_t done = 0;
    s->stalled = false;
    while (done < n) {
        if (s->pcm_at == s->pcm_len) {
            int r = stream_step(s);
            s->stalled = r == LATER;
            if (r != GOT) break;
        }
        uint32_t some = (uint32_t)(s->pcm_len - s->pcm_at);
        if (some > n - done) some = n - done;
        memcpy(out + done * 2, s->pcm + s->pcm_at * 2, some * 2 * sizeof(float));
        s->pcm_at += (int)some;
        done += some;
    }
    return done;
}

static void stream_free(Stream *s) {
    if (!s) return;
    if (s->opus) opus_decoder_destroy(s->opus);
    if (!s->users || atomic_fetch_sub(s->users, 1) == 1) {
        free(s->cues);
        free(s->have);
        free(s->data);
        free(s->users);
    }
    free(s);
}

static Stream *stream_new(size_t size) {
    if (!size || size > MAX_STREAM) return NULL;
    Stream *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->size = size;
    s->data = calloc(size, 1);
    s->have = calloc((size - 1) / PART + 1, sizeof *s->have);
    s->cues = calloc(MAX_CUES, sizeof *s->cues);
    s->users = malloc(sizeof *s->users);
    if (s->users) atomic_init(s->users, 1);
    if (s->data && s->have && s->cues && s->users) return s;
    stream_free(s);
    return NULL;
}

// A second reader of an open stream, at its start, with a decoder of its own.
static Stream *stream_share(const Stream *of) {
    Stream *s = malloc(sizeof *s);
    if (!s) return NULL;
    *s = *of;
    int error;
    s->opus = opus_decoder_create(RATE, 2, &error);
    if (!s->opus) { free(s); return NULL; }
    atomic_fetch_add(s->users, 1);
    stream_seek(s, 0);
    return s;
}
