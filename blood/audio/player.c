// Two decks into one output: decode, crossfade, equalise, limit. miniaudio picks the platform's
// own output (CoreAudio, AAudio, ALSA/PulseAudio/PipeWire, WASAPI).
//
// A handover is armed ahead of time and runs on the audio thread, so a song change does not wait
// for the UI. `g.lock` guards everything the callback reads; files are opened and closed outside it.
#if defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__) && !defined(__OBJC__)
// iOS's audio session is Objective-C: `ios/player.m` includes this file, and alone it is empty.
typedef int bc_audio_in_player_m;
#else
#ifdef __linux__
#define _GNU_SOURCE  // for what `onnx.h` asks of the system
#endif
#include "sys.h"
#ifdef _WIN32
// Windows deletes or renames a file that is open only if whoever opened it lets it: a song that plays may go too, as elsewhere.
// So what miniaudio opens to read is opened here, or with that word added.
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#undef FILE_SHARE_READ
#define FILE_SHARE_READ (0x00000001 | FILE_SHARE_DELETE)
static FILE *open_shared(const wchar_t *path) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { errno = ENOENT; return NULL; }
    int fd = _open_osfhandle((intptr_t)h, _O_RDONLY | _O_BINARY);
    if (fd < 0) { CloseHandle(h); return NULL; }
    FILE *f = _fdopen(fd, "rb");
    if (!f) _close(fd);
    return f;
}
#define _wfopen(path, mode) open_shared(path)
#define _wfopen_s(out, path, mode) ((*(out) = open_shared(path)) ? 0 : ENOENT)
#endif
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_ENGINE
#define MINIAUDIO_IMPLEMENTATION
#include "vendor/miniaudio.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { RATE = 48000, CHUNK = 256, SLOTS = 20, FITS = 10, CURVE = 65 };

#include "stream.h"
#include "live.h"
#include "packed.h"
#include "dsd.h"
#include "mixer.h"
#include "study.h"
#include "voice.h"
#include "stems.h"
#include "plain.h"

// A file, one of the kinds in `packed.h`, a stream or a broadcast.
typedef struct {
    ma_decoder *decoder;
    Packed *packed;
    Stream *stream;
    Live *live;
    uint64_t at, frames;
    char *path;    // of a file, and its own samples, once `exact.h` wants them
    char *name;    // where the file is, for `sing.h`
    Plain *plain;
    bool no_plain;
} Deck;

// Doubles: at 20 Hz the poles are too near to the edge for less.
typedef struct { double b0, b1, b2, a1, a2, x1[2], x2[2], y1[2], y2[2]; } Biquad;

static struct {
    ma_mutex lock;
    ma_context context;
    ma_device device;
    ma_device_id chosen;  // the output asked for, when `has_chosen`
    bool ready, has_context, has_chosen, has_device, playing, ended;
    Deck deck[2];
    int live;
    uint32_t handovers;
    struct {
        bool armed;
        uint64_t start, length, delay;
        double beat;  // the waiting song's, in seconds
        uint32_t echo;  // frames between two repeats, 0 for none
        Side out, in;
    } mix;
    Stretch stretch[2];  // one for each deck
    // The equalizer's, and after them those that correct the headphones.
    Biquad eq[SLOTS + FITS];
    float fit;
    float preamp, reduction, volume, heard;
    float side[2], sided[2];     // the balance: each side should be so loud, and is
    float level[2], leveled[2];  // how loud each deck should be, and is
    double speed;
    bool skip;       // silence is left out
    uint32_t quiet;  // frames of it so far
} g;
// How fast everything goes: one more stretch, behind the mix of the two decks.
static Stretch pace;
static uint64_t pace_end;  // where the last song ended in it

// Bit-perfect sound: see `exact.h`. All of this is as it is here while the setting is off. HOLD is silence until the
// window's thread has found the way for the song.
static struct {
    enum { USUAL, HOLD, EXACT } mode;
    bool wanted, ready;    // the setting, and whether there is a DAC for it
    bool open, deepest;    // the DAC is; and with all the bits it has
    bool ending, turn;     // the last of a song is on its way out; the next one waits for the DAC to be opened anew
    uint32_t rate, bits, late, tail;
} exact;

static bool on_deck(const Deck *d) { return d->decoder || d->packed || d->stream || d->live; }
// It has to wait for more to arrive.
static bool stalls(const Deck *d) { return d->stream ? d->stream->stalled : d->live && d->live->stalled; }

// Reads up to `n` stereo frames of the song as it is.
static uint32_t deck_song(Deck *d, float *out, uint32_t n) {
    ma_uint64 got = 0;
    if (d->stream && n) got = stream_read(d->stream, out, n);
    else if (d->live && n) got = live_read(d->live, out, n);
    else if (d->packed && n) got = packed_read(d->packed, out, n);
    else if (d->decoder && n) ma_decoder_read_pcm_frames(d->decoder, out, n, &got);
    return (uint32_t)got;
}
// The same, with its voice and instruments as loud as karaoke has them.
static uint32_t deck_raw(Deck *d, float *out, uint32_t n) {
    Cut *c = &cuts[d - g.deck];
    cut_tend(c, d->live);
    uint32_t done = cut_tail(c, out, n);
    while (done < n && c->on) {
        float in[CHUNK * 2];
        uint32_t want = c->warm < CUT_FFT ? CUT_FFT - c->warm : n - done, got = 0;
        if (want > CHUNK) want = CHUNK;
        if (!c->over) {
            got = deck_song(d, in, want);
            c->owed += got;
            if (got < want && !stalls(d)) c->over = true;
        }
        // Its last sound comes out when so much silence has gone in.
        const bool waits = got < want && !c->over;
        if (c->over && !c->owed) return done;
        if (c->over) { memset(in + got * 2, 0, (want - got) * 2 * sizeof(float)); got = want; }
        done += cut_run(c, in, got, out + done * 2);
        if (waits) return done;
        if (cut_leave(c)) done += cut_tail(c, out + done * 2, n - done);
    }
    if (done < n) {
        uint32_t got = deck_song(d, out + done * 2, n - done);
        c->pos += got;
        c->fresh &= !got;
        done += got;
    }
    return done;
}

static uint32_t deck_stretched(Deck *d, Stretch *s, float *out, uint32_t n) {
    uint32_t done = 0;
    while (done < n && stretching(s)) {
        if (s->leaving) {
            uint32_t some = s->have < n - done ? s->have : n - done;
            memcpy(out + done * 2, s->in, some * 2 * sizeof(float));
            stretch_forget(s, s->base + some);
            s->at = (double)s->base;
            done += some;
            if (!s->have) s->leaving = false;
        } else if (s->out_at < s->out_len) {
            uint32_t some = s->out_len - s->out_at < n - done ? s->out_len - s->out_at : n - done;
            memcpy(out + done * 2, s->out + s->out_at * 2, some * 2 * sizeof(float));
            s->out_at += some;
            s->at += some * s->rate;
            done += some;
        } else {
            uint32_t want = stretch_needs(s), got = deck_raw(d, s->in + s->have * 2, want);
            s->have += got;
            if (got == want) { stretch_piece(s); continue; }
            if (stalls(d)) break;
            // The song is over: what is left of it goes as it is.
            stretch_forget(s, s->went);
            s->running = false;
            s->leaving = true;
            s->rate = 1;
        }
    }
    d->at = (uint64_t)s->at;
    return done;
}

// Reads up to `n` stereo frames and pads the rest with silence.
static uint32_t deck_read(int which, float *out, uint32_t n) {
    Deck *d = &g.deck[which];
    uint32_t got = stretching(&g.stretch[which]) ? deck_stretched(d, &g.stretch[which], out, n) : 0;
    if (got < n && !stretching(&g.stretch[which])) {
        uint32_t more = deck_raw(d, out + got * 2, n - got);
        d->at += more;
        got += more;
    }
    memset(out + got * 2, 0, (n - got) * 2 * sizeof(float));
    // It glides, as the volume does.
    float *is = &g.leveled[which], to = g.level[which];
    if (to != 1 || *is != 1) {
        for (uint32_t i = 0; i < got; i++) {
            *is += (to - *is) * 0.002f;
            out[i * 2] *= *is;
            out[i * 2 + 1] *= *is;
        }
        if (fabsf(to - *is) < 1e-5f) *is = to;
    }
    return got;
}

static void sing_choose(void);
static void hand_over(void) {
    g.stretch[g.live].rate = 1;
    g.stretch[g.live].running = g.stretch[g.live].leaving = false;
    g.live = !g.live;
    stretch_ease(&g.stretch[g.live], g.mix.beat);
    if (g.mix.echo) echo.left = (uint64_t)echo.delay * ECHO_REPEATS;
    g.mix.armed = false;
    g.handovers++;
    sing_choose();
}

#include "bands.h"

static void render_chunk(float *out, uint32_t n) {
    uint64_t from = g.deck[g.live].at;
    uint32_t got = deck_read(g.live, out, n);
    // A song that has to wait stands still, and so does a handover.
    bool stalled = got < n && stalls(&g.deck[g.live]), over = got < n && !stalled;
    if (g.mix.armed && !stalled) {
        uint64_t in_start = g.mix.start + g.mix.delay, end = g.mix.start + g.mix.length;
        uint32_t lead = from >= in_start ? 0 : in_start - from < n ? (uint32_t)(in_start - from) : n;
        // The file can be shorter than its header says; never wait past its real end.
        if (over && lead > got) lead = got;
        float in[CHUNK * 2] = {0};
        if (lead < n) deck_read(!g.live, in + lead * 2, n - lead);
        for (uint32_t at = 0; at < n; at += STEP) {
            uint32_t some = n - at < STEP ? n - at : STEP;
            double each = g.mix.length ? 1.0 / (double)g.mix.length : 1, x = ((double)(from + at) - (double)g.mix.start) * each;
            if (x >= 0) side_run(&g.mix.out, out + at * 2, some, x);
            if (lead < at + some) side_run(&g.mix.in, in + at * 2, some, x);
            for (uint32_t i = at; i < at + some; i++) {
                double y = g.mix.length ? ((double)(from + i) - (double)g.mix.start) * each : from + i >= g.mix.start ? 1 : 0;
                float ga = curve_at(g.mix.out.lanes[GAIN], y), gb = over ? 1.0f : curve_at(g.mix.in.lanes[GAIN], y);
                float send = g.mix.echo && y >= 0 ? curve_at(g.mix.out.lanes[ECHO], y) : 0;
                for (uint32_t c = 0; c < 2; c++) {
                    float dry = out[i * 2 + c], wet = g.mix.echo && y >= 0 ? echo_run((int)c, dry * send) : 0;
                    out[i * 2 + c] = dry * ga + wet + in[i * 2 + c] * gb;
                }
                if (g.mix.echo && y >= 0) echo_step();
            }
        }
        if (over || from + n >= end) {
            hand_over();
            if (exact.ready) { exact.mode = HOLD; exact.tail = RATE / 10; }
        }
        return;
    }
    if (over) {
        g.playing = false;
        g.ended = true;
    }
    // What still rings from the song before.
    for (uint32_t i = 0; i < n && echo.left && !stalled; i++, echo.left--) {
        for (uint32_t c = 0; c < 2; c++) out[i * 2 + c] += echo_run((int)c, 0);
        echo_step();
    }
}

// The next of the sound, without the silences when they are to be left out: what is under -48 dB for
// longer than a fifth of a second. A mix keeps its time, and a broadcast has nothing to spare.
enum { HUSH = RATE / 5, HURRY = 24 };
static void next_chunk(float *out, uint32_t n) {
    for (int i = 0; i < HURRY; i++) {
        bool mixing = g.mix.armed && g.deck[g.live].at + n >= g.mix.start, was = g.ended;
        render_chunk(out, n);
        if (g.ended && !was) pace_end = pace.base + pace.have + n;
        Deck *d = &g.deck[g.live];
        if (!g.skip || !g.playing || mixing || d->live || stalls(d)) { g.quiet = 0; return; }
        for (uint32_t k = 0; k < n * 2; k++) if (fabsf(out[k]) > 0.004f) { g.quiet = 0; return; }
        if ((g.quiet += n) <= HUSH) return;
    }
}

static void pace_flush(void) { stretch_start(&pace, g.speed, 0); g.quiet = 0; voice_clear(); }

static void paced(float *out, uint32_t n) {
    double to = g.deck[g.live].live ? 1 : g.speed;
    if (to != pace.rate && !pace.leaving) {
        if (!stretching(&pace)) stretch_start(&pace, to, 0);
        pace.rate = to;
    }
    uint32_t done = 0;
    while (done < n && stretching(&pace)) {
        if (pace.leaving) {
            uint32_t some = pace.have < n - done ? pace.have : n - done;
            memcpy(out + done * 2, pace.in, some * 2 * sizeof(float));
            stretch_forget(&pace, pace.base + some);
            pace.at = (double)pace.base;
            done += some;
            if (!pace.have) pace.leaving = false;
        } else if (pace.out_at < pace.out_len) {
            uint32_t some = pace.out_len - pace.out_at < n - done ? pace.out_len - pace.out_at : n - done;
            memcpy(out + done * 2, pace.out + pace.out_at * 2, some * 2 * sizeof(float));
            pace.out_at += some;
            pace.at += some * pace.rate;
            done += some;
        } else {
            for (uint32_t want = stretch_needs(&pace); want;) {
                uint32_t some = want < CHUNK ? want : CHUNK;
                next_chunk(pace.in + pace.have * 2, some);
                pace.have += some;
                want -= some;
            }
            stretch_piece(&pace);
        }
    }
    if (done < n) next_chunk(out + done * 2, n - done);
}

static void equalise(float *out, uint32_t n) {
    for (int s = 0; s < SLOTS + FITS; s++) {
        Biquad *q = &g.eq[s];
        if (q->b0 == 1 && q->b1 == 0 && q->b2 == 0 && q->a1 == 0 && q->a2 == 0) {
            // Flat: only keep its history, so bringing the band back in does not click.
            for (int c = 0; c < 2; c++) {
                if (n < 2) continue;
                q->x1[c] = q->y1[c] = out[(n - 1) * 2 + c];
                q->x2[c] = q->y2[c] = out[(n - 2) * 2 + c];
            }
            continue;
        }
        for (uint32_t i = 0; i < n; i++) for (int c = 0; c < 2; c++) {
            double x = out[i * 2 + c];
            double y = q->b0 * x + q->b1 * q->x1[c] + q->b2 * q->x2[c] - q->a1 * q->y1[c] - q->a2 * q->y2[c];
            q->x2[c] = q->x1[c]; q->x1[c] = x;
            q->y2[c] = q->y1[c]; q->y1[c] = y;
            out[i * 2 + c] = (float)y;
        }
    }
    // `bitchord.eq.PeakLimiter`, which has the tests: instant attack, 100 ms release.
    const float ceiling = 0.985f, release = 1.0f - expf(-1.0f / (0.1f * RATE));
    for (uint32_t i = 0; i < n; i++) {
        float l = out[i * 2] * g.preamp * g.fit, r = out[i * 2 + 1] * g.preamp * g.fit;
        float peak = fmaxf(fabsf(l), fabsf(r)), wanted = peak > ceiling ? ceiling / peak : 1.0f;
        g.reduction = wanted < g.reduction ? wanted : g.reduction + (wanted - g.reduction) * release;
        if (pitches.on) pitches_put((l + r) * 0.5f * g.reduction);
        // The volume glides, over some 10 ms, so that moving it does not crackle.
        g.heard += (g.volume - g.heard) * 0.002f;
        for (int c = 0; c < 2; c++) g.sided[c] += (g.side[c] - g.sided[c]) * 0.002f;
        out[i * 2] = l * g.reduction * g.heard * g.sided[0];
        out[i * 2 + 1] = r * g.reduction * g.heard * g.sided[1];
    }
}

static void render(float *out, uint32_t frames) {
    ma_mutex_lock(&g.lock);
    while (frames) {
        uint32_t n = frames < CHUNK ? frames : CHUNK;
        // The last of a song is still in `pace` when the song is over.
        if (exact.mode != USUAL) {
            memset(out, 0, n * 2 * sizeof(float));
            exact.tail -= exact.mode == HOLD && n < exact.tail ? n : exact.mode == HOLD ? exact.tail : 0;
        } else if (g.playing || (g.ended && stretching(&pace) && pace.at < (double)pace_end)) {
            paced(out, n);
            voice_run(out, n);
            room_run(out, n);
            equalise(out, n);
        } else {
            memset(out, 0, n * 2 * sizeof(float));
        }
        out += n * 2;
        frames -= n;
    }
    ma_mutex_unlock(&g.lock);
}

#include "cast.h"

static void on_device(ma_device *d, void *out, const void *in, ma_uint32 frames) {
    (void)d; (void)in;
    render(out, frames);
    cast_take(out, frames);
}

static bool start_device(ma_context *context, const ma_device_id *id) {
    ma_device_config c = ma_device_config_init(ma_device_type_playback);
    c.playback.format = ma_format_f32;
    c.playback.channels = 2;
    c.playback.pDeviceID = id;
    c.sampleRate = RATE;
    c.dataCallback = on_device;
    if (ma_device_init(context, &c, &g.device) != MA_SUCCESS) return false;
    if (ma_device_start(&g.device) != MA_SUCCESS) { ma_device_uninit(&g.device); return false; }
    g.has_device = true;
    return true;
}

// Opens the output. 0 when sound will come out, 1 when only `bc_audio_render` works, -1 on failure.
int32_t bc_audio_open(bool with_device) {
    if (!g.ready) {
        if (ma_mutex_init(&g.lock) != MA_SUCCESS) return -1;
        g.ready = true;
        g.preamp = g.reduction = g.volume = g.heard = g.side[0] = g.side[1] = g.sided[0] = g.sided[1] = 1;
        g.stretch[0].rate = g.stretch[1].rate = pace.rate = g.speed = 1;
        g.level[0] = g.level[1] = g.leveled[0] = g.leveled[1] = 1;
        for (int i = 0; i < SLOTS + FITS; i++) g.eq[i].b0 = 1;
        g.fit = 1;
    }
    if (g.has_device) return 0;
    if (!with_device) return 1;
    // iOS: play on with the ring switch off or the app in the background, and never ask to record.
    ma_context_config config = ma_context_config_init();
    config.coreaudio.sessionCategory = ma_ios_session_category_playback;
    ma_backend all[MA_BACKEND_COUNT];
    size_t n = 0;
    if (ma_get_enabled_backends(all, MA_BACKEND_COUNT, &n) != MA_SUCCESS) return 1;
    // The first that has an output that opens, as `ma_device_init_ex` does, but the context is kept.
    for (size_t i = 0; i < n; i++) {
        if (ma_context_init(&all[i], 1, &config, &g.context) != MA_SUCCESS) continue;
        if (start_device(&g.context, NULL)) { g.has_context = true; return all[i] == ma_backend_null ? 1 : 0; }
        ma_context_uninit(&g.context);
    }
    return 1;
}

enum { OUTPUTS = 32 };
static struct { ma_device_id id; char name[MA_MAX_DEVICE_NAME_LENGTH + 1]; bool main; } outputs[OUTPUTS];
static uint32_t n_outputs;

// Looks for the outputs there are now, and says how many.
uint32_t bc_audio_outputs(void) {
    ma_device_info *found;
    ma_uint32 n = 0;
    n_outputs = 0;
    if (!g.has_context || g.context.backend == ma_backend_null) return 0;
    if (ma_context_get_devices(&g.context, &found, &n, NULL, NULL) != MA_SUCCESS) return 0;
    for (ma_uint32 i = 0; i < n && n_outputs < OUTPUTS; i++) {
        outputs[n_outputs].id = found[i].id;
        memcpy(outputs[n_outputs].name, found[i].name, sizeof(outputs[0].name));
        outputs[n_outputs++].main = found[i].isDefault;
    }
    return n_outputs;
}

// One of them: its name's length, with bit 30 set when it is in use and bit 31 when it is the system's own.
uint32_t bc_audio_output(uint32_t i, uint8_t *name, size_t cap) {
    if (i >= n_outputs) return 0;
    size_t len = strlen(outputs[i].name);
    if (len > cap) len = cap;
    memcpy(name, outputs[i].name, len);
    bool on = g.has_device && (g.has_chosen ? ma_device_id_equal(&g.chosen, &outputs[i].id) : outputs[i].main);
    return (uint32_t)len | (on ? 1u << 30 : 0) | (outputs[i].main ? 1u << 31 : 0);
}

static void exact_park(void);
// Moves the sound to an output from the last look. The song stays where it is; when the output can't
// be opened, the sound goes back to the one it came from.
bool bc_audio_use(uint32_t i) {
    if (i >= n_outputs || !g.has_context) return false;
    exact_park();
    if (g.has_device) { ma_device_uninit(&g.device); g.has_device = false; }
    // The system's own is followed, not pinned: it moves when the user moves it.
    if (start_device(&g.context, outputs[i].main ? NULL : &outputs[i].id)) {
        g.has_chosen = !outputs[i].main;
        g.chosen = outputs[i].id;
        return true;
    }
    if (!start_device(&g.context, g.has_chosen ? &g.chosen : NULL) && start_device(&g.context, NULL)) g.has_chosen = false;
    return false;
}

// The same for an output Android has a number for: it lists only the default here, so java/ says which there are.
// The system's own is 0.
bool bc_audio_use_id(int32_t id) {
    if (!g.has_context || g.context.backend != ma_backend_aaudio) return false;
    exact_park();
    ma_device_id to = {0};
    to.aaudio = id;
    if (g.has_device) { ma_device_uninit(&g.device); g.has_device = false; }
    if (start_device(&g.context, id ? &to : NULL)) {
        g.has_chosen = id != 0;
        g.chosen = to;
        return true;
    }
    if (start_device(&g.context, NULL)) g.has_chosen = false;
    return false;
}

static ma_decoder *open_file(const uint8_t *path, size_t len) {
    char name[4096];
    if (len >= sizeof name) return NULL;
    memcpy(name, path, len);
    name[len] = 0;
    ma_decoder *d = malloc(sizeof *d);
    if (!d) return NULL;
    ma_decoder_config c = ma_decoder_config_init(ma_format_f32, 2, RATE);
    with_dsd(&c);
#ifdef _WIN32
    wchar_t wide[4096];
    ma_result r = MultiByteToWideChar(CP_UTF8, 0, name, -1, wide, 4096)
        ? ma_decoder_init_file_w(wide, &c, d) : MA_INVALID_ARGS;
#else
    ma_result r = ma_decoder_init_file(name, &c, d);
#endif
    if (r == MA_SUCCESS) return d;
    free(d);
    return NULL;
}

static void close_deck(Deck old) {
    plain_free(old.plain);
    free(old.path);
    free(old.name);
    if (old.decoder) { ma_decoder_uninit(old.decoder); free(old.decoder); }
    packed_free(old.packed);
    stream_free(old.stream);
    live_free(old.live);
}

static void sing_forget(int which), sing_follow(void);
static char *kept_name(const uint8_t *path, size_t len) {
    char *name = malloc(len + 1);
    if (name) { memcpy(name, path, len); name[len] = 0; }
    return name;
}

// Puts a song on the live deck, or on the waiting one, and disarms any handover.
static double put_on(bool waiting, Deck fresh) {
    ma_mutex_lock(&g.lock);
    int which = waiting ? !g.live : g.live;
    Deck *d = &g.deck[which], old = *d;
    *d = fresh;
    stretch_start(&g.stretch[which], 1, fresh.at);
    sing_forget(which);
    cut_reset(&cuts[which], fresh.at);
    g.mix.armed = false;
    g.level[which] = g.leveled[which] = 1;
    if (!waiting) {
        g.ended = false;
        echo.left = 0;
        pace_flush();
        exact.ending = exact.turn = false;
        exact.tail = 0;
        if (exact.ready || exact.mode == EXACT) exact.mode = HOLD;
    }
    ma_mutex_unlock(&g.lock);
    close_deck(old);
    sing_follow();
    return (double)fresh.frames / RATE;
}

static FILE *open_plain(const uint8_t *path, size_t len) {
    char name[4096];
    if (len >= sizeof name) return NULL;
    memcpy(name, path, len);
    name[len] = 0;
#ifdef _WIN32
    wchar_t wide[4096];
    return MultiByteToWideChar(CP_UTF8, 0, name, -1, wide, 4096) ? _wfopen(wide, L"rb") : NULL;
#else
    return fopen(name, "rb");
#endif
}

static Packed *open_packed(const uint8_t *path, size_t len) {
    FILE *f = open_plain(path, len);
    if (!f) return NULL;
    uint8_t head[12], *all = NULL;
    if (fread(head, 1, 12, f) == 12 && is_packed(head, 12) && !fseek(f, 0, SEEK_END)) {
        long size = ftell(f);
        if (size > 12 && (size_t)size <= MAX_STREAM && !fseek(f, 0, SEEK_SET)) all = malloc((size_t)size);
        if (all && fread(all, 1, (size_t)size, f) == (size_t)size) { fclose(f); return packed_open(all, (size_t)size); }
    }
    free(all);
    fclose(f);
    return NULL;
}

// A WebM file, which is what a downloaded song is: a stream that is all here.
static Stream *open_webm(const uint8_t *path, size_t len) {
    if (len < 5 || memcmp(path + len - 5, ".webm", 5)) return NULL;
    FILE *f = open_plain(path, len);
    if (!f) return NULL;
    long size = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
    Stream *s = size > 0 && !fseek(f, 0, SEEK_SET) ? stream_new((size_t)size) : NULL;
    bool ok = s && fread(s->data, 1, s->size, f) == s->size;
    fclose(f);
    if (ok) for (size_t p = 0; p * PART < s->size; p++) atomic_store(&s->have[p], true);
    if (ok && stream_open(s) == GOT) return s;
    stream_free(s);
    return NULL;
}

// Opens a song on the live deck, or on the waiting one, `at` seconds in, and disarms any handover.
// Returns its length in seconds, or -1 when the file can't be played.
double bc_audio_load(bool waiting, const uint8_t *path, size_t len, double at) {
    if (!g.ready) return -1;
    ma_uint64 frames = 0, start = at > 0 ? (ma_uint64)(at * RATE) : 0;
    Stream *webm = open_webm(path, len);
    if (webm) {
        frames = (ma_uint64)(webm->seconds * RATE);
        if (start > frames) start = 0;
        if (start) stream_seek(webm, start);
        return put_on(waiting, (Deck){ .stream = webm, .at = start, .frames = frames, .name = kept_name(path, len) });
    }
    Packed *packed = open_packed(path, len);
    if (packed) {
        if (start > packed->frames) start = 0;
        packed_seek(packed, start);
        return put_on(waiting, (Deck){ .packed = packed, .at = start, .frames = packed->frames, .name = kept_name(path, len) });
    }
    ma_decoder *fresh = open_file(path, len);
    if (!fresh) return -1;
    ma_decoder_get_length_in_pcm_frames(fresh, &frames);
    if (start && ma_decoder_seek_to_pcm_frame(fresh, start) != MA_SUCCESS) start = 0;
    return put_on(waiting, (Deck){ .decoder = fresh, .at = start, .frames = frames, .path = kept_name(path, len), .name = kept_name(path, len) });
}

// Streams that are not on a deck yet. Only the window's thread adds, fills and removes streams, and
// the audio thread reads a part only once its flag is up, so filling one needs no lock.
static Stream *loose[2];
static uint32_t last_stream;

static Stream **loose_stream(uint32_t id) {
    for (int i = 0; id && i < 2; i++) if (loose[i] && loose[i]->id == id) return &loose[i];
    return NULL;
}
static Stream *find_stream(uint32_t id) {
    Stream **s = loose_stream(id);
    if (s) return *s;
    for (int i = 0; id && i < 2; i++) if (g.deck[i].stream && g.deck[i].stream->id == id) return g.deck[i].stream;
    return NULL;
}

// Makes room for a song of `size` bytes: its number, or 0. The older of two that wait makes way.
uint32_t bc_audio_stream(uint64_t size) {
    Stream *s = g.ready && size <= MAX_STREAM ? stream_new((size_t)size) : NULL;
    if (!s) return 0;
    if (!++last_stream) last_stream = 1;
    s->id = last_stream;
    stream_free(loose[0]);
    loose[0] = loose[1];
    loose[1] = s;
    return s->id;
}

// Where the next part it needs starts, or -1 for none. A part is PART bytes, or up to the end.
int64_t bc_audio_stream_want(uint32_t id) {
    Stream *s = find_stream(id);
    if (!s) return -1;
    ma_mutex_lock(&g.lock);
    size_t from = s->at / PART;
    ma_mutex_unlock(&g.lock);
    for (size_t p = from; p < from + AHEAD && p * PART < s->size; p++) if (!atomic_load(&s->have[p])) return (int64_t)(p * PART);
    return -1;
}

// Takes in the part that starts at `at`. False when it is not a whole one.
bool bc_audio_stream_fill(uint32_t id, uint64_t at, const uint8_t *bytes, size_t len) {
    Stream *s = find_stream(id);
    if (!s || at % PART || at >= s->size) return false;
    size_t whole = s->size - (size_t)at < PART ? s->size - (size_t)at : PART;
    if (len != whole || atomic_load(&s->have[at / PART])) return false;
    memcpy(s->data + at, bytes, len);
    atomic_store(&s->have[at / PART], true);
    return true;
}

// Puts a stream on the live deck or the waiting one, from its start. Its length in seconds, -1 when
// it can't be played, or -2 when too little of it is here.
double bc_audio_stream_load(uint32_t id, bool waiting) {
    Stream **at = loose_stream(id), *s = at ? *at : NULL;
    if (!s && g.ready) {
        // It may be on the waiting deck already, and is wanted from its start again.
        ma_mutex_lock(&g.lock);
        Deck *d = &g.deck[!g.live];
        if (id && d->stream && d->stream->id == id) {
            s = d->stream;
            plain_free(d->plain);
            free(d->name);
            *d = (Deck){0};
            stretch_start(&g.stretch[!g.live], 1, 0);
            g.mix.armed = false;
            stream_seek(s, 0);
        }
        ma_mutex_unlock(&g.lock);
    }
    if (!s) return -1;
    int r = stream_open(s);
    if (r == LATER) return -2;
    if (at) *at = NULL;
    if (r == OVER) { stream_free(s); return -1; }
    return put_on(waiting, (Deck){ .stream = s, .frames = (uint64_t)(s->seconds * RATE) });
}

// The broadcast that is not on a deck yet.
static Live *loose_live;

static Live *find_live(uint32_t id) {
    if (id && loose_live && loose_live->id == id) return loose_live;
    for (int i = 0; id && i < 2; i++) if (g.deck[i].live && g.deck[i].live->id == id) return g.deck[i].live;
    return NULL;
}

// Makes ready for a live broadcast: its number, or 0. One that waited makes way.
uint32_t bc_audio_live(void) {
    Live *l = g.ready ? live_new() : NULL;
    if (!l) return 0;
    if (!++last_stream) last_stream = 1;
    l->id = last_stream;
    live_free(loose_live);
    loose_live = l;
    return l->id;
}

// Seconds of it that are here and not yet played, or -1 when it is gone.
double bc_audio_live_here(uint32_t id) {
    Live *l = find_live(id);
    return l ? (double)live_here(l) / RATE : -1;
}

// Takes in the next piece. `lock` is empty, or the 16 bytes of its key and the 16 of its vector.
// False when there is nothing to play in it.
bool bc_audio_live_feed(uint32_t id, const uint8_t *bytes, size_t len, const uint8_t *lock, size_t lock_len) {
    Live *l = find_live(id);
    if (!l || !len) return false;
    if (lock_len != 32) return !lock_len && live_feed(l, bytes, len);
    uint8_t *open = malloc(len);
    if (!open) return false;
    memcpy(open, bytes, len);
    size_t n = cbc_unlock(open, len, lock);
    bool good = n && live_feed(l, open, n);
    free(open);
    return good;
}

// The last piece is in.
void bc_audio_live_over(uint32_t id) {
    Live *l = find_live(id);
    if (l) atomic_store(&l->over, true);
}

// Puts a broadcast on the live deck or the waiting one. 0, -1 when it is gone, or -2 when too little
// of it is here.
double bc_audio_live_load(uint32_t id, bool waiting) {
    if (!id || !loose_live || loose_live->id != id) return -1;
    if (live_here(loose_live) < SETTLE && !atomic_load(&loose_live->over)) return -2;
    Live *l = loose_live;
    loose_live = NULL;
    return put_on(waiting, (Deck){ .live = l });
}

// What has been read of the live song and is not heard yet.
static double unheard(void) {
    return (stretching(&pace) ? (double)(pace.base + pace.have) - pace.at : 0) + voice_behind() * pace.rate;
}

static void deck_seek(int which, uint64_t to) {
    Deck *d = &g.deck[which];
    if (d->live) return;
    if (d->frames && to > d->frames) to = d->frames;
    if (exact.mode == EXACT && d->plain) { plain_seek(d->plain, scaled(to, d->plain->rate, RATE)); d->at = to; }
    else if (d->stream) { stream_seek(d->stream, to); d->at = to; }
    else if (d->packed) { packed_seek(d->packed, to); d->at = to; }
    else if (d->decoder && ma_decoder_seek_to_pcm_frame(d->decoder, to) == MA_SUCCESS) d->at = to;
    stretch_start(&g.stretch[which], 1, d->at);
    cut_reset(&cuts[which], d->at);
}

// Hands over to the waiting deck `start` seconds into the live song, across `length` seconds. The
// waiting song comes in `delay` seconds after that, `at` seconds into itself, at `rate` of its own
// tempo, which it goes back to afterwards, a little each `beat`. The last beats repeat every `echo`
// seconds, 0 for not. `lanes` are the outgoing song's LANES curves and then the incoming one's, each
// of CURVE values, evenly spaced.
bool bc_audio_mix(double start, double length, double delay, double at, double rate, double beat, double repeat, const float *lanes, size_t n) {
    if (!g.ready || n != LANES * CURVE * 2 || !(start >= 0) || !(length >= 0) || !(delay >= 0) || !(at >= 0) || !(rate > 0.5) || !(rate < 2) || !(repeat >= 0)) return false;
    ma_mutex_lock(&g.lock);
    g.mix.armed = false;
    bool ok = on_deck(&g.deck[!g.live]);
    int waiting = !g.live;
    ma_mutex_unlock(&g.lock);
    if (!ok) return false;
    // What goes to a DAC as it is goes whole.
    if (exact.ready) { at = repeat = 0; rate = 1; }
    // Finding the place can take a moment, and until the mix is armed nobody else reads that deck.
    uint64_t to = (uint64_t)(at * RATE);
    if (g.deck[waiting].at != to || stretching(&g.stretch[waiting])) deck_seek(waiting, to);
    ma_mutex_lock(&g.lock);
    if (rate != 1 && !g.deck[waiting].live) stretch_start(&g.stretch[waiting], rate, g.deck[waiting].at);
    g.mix.start = (uint64_t)(start * RATE);
    g.mix.length = (uint64_t)(length * RATE);
    g.mix.delay = (uint64_t)(delay * RATE);
    g.mix.beat = beat;
    g.mix.echo = (uint32_t)(held(repeat, 0, 1) * RATE);
    g.mix.out = g.mix.in = (Side){0};
    memcpy(g.mix.out.lanes, lanes, sizeof g.mix.out.lanes);
    memcpy(g.mix.in.lanes, lanes + LANES * CURVE, sizeof g.mix.in.lanes);
    if (g.mix.echo) echo_start(g.mix.echo);
    g.mix.armed = true;
    ma_mutex_unlock(&g.lock);
    return true;
}

// Takes back an armed handover.
void bc_audio_unmix(void) {
    if (!g.ready) return;
    ma_mutex_lock(&g.lock);
    g.mix.armed = false;
    ma_mutex_unlock(&g.lock);
}

#include "exact.h"

void bc_audio_play(bool on) {
    if (!g.ready) return;
    ma_mutex_lock(&g.lock);
    g.playing = on && on_deck(&g.deck[g.live]) && !g.ended;
    ma_mutex_unlock(&g.lock);
    exact_settle();
}

// Moves the live song. A handover armed for the old position is dropped.
void bc_audio_seek(double at) {
    if (!g.ready) return;
    ma_mutex_lock(&g.lock);
    // A broadcast has no other place to go.
    if (!g.deck[g.live].live) {
        deck_seek(g.live, at > 0 ? (uint64_t)(at * RATE) : 0);
        g.mix.armed = false;
        g.ended = false;
        echo.left = 0;
        pace_flush();
        exact.ending = exact.turn = false;
        exact.tail = 0;
    }
    ma_mutex_unlock(&g.lock);
}

// Five coefficients for each slot, and the make-up gain.
static bool set_filters(int from, int count, const double *c, size_t n, float *gain, float to) {
    if (!g.ready || n != (size_t)count * 5) return false;
    ma_mutex_lock(&g.lock);
    for (int i = from; i < from + count; i++, c += 5) {
        Biquad *q = &g.eq[i];
        q->b0 = c[0]; q->b1 = c[1]; q->b2 = c[2]; q->a1 = c[3]; q->a2 = c[4];
    }
    *gain = to;
    ma_mutex_unlock(&g.lock);
    return true;
}
bool bc_audio_eq(const double *c, size_t n, float preamp) { return set_filters(0, SLOTS, c, n, &g.preamp, preamp); }
// The same for the headphones.
bool bc_audio_fit(const double *c, size_t n, float preamp) { return set_filters(SLOTS, FITS, c, n, &g.fit, preamp); }

// How loud everything is, from 0 to 1.
void bc_audio_volume(float gain) {
    if (!g.ready || !(gain >= 0) || gain > 1) return;
    ma_mutex_lock(&g.lock);
    g.volume = gain;
    ma_mutex_unlock(&g.lock);
}

// And each side of it, from 0 to 1.
void bc_audio_balance(float left, float right) {
    if (!g.ready || !(left >= 0) || left > 1 || !(right >= 0) || right > 1) return;
    ma_mutex_lock(&g.lock);
    g.side[0] = left;
    g.side[1] = right;
    ma_mutex_unlock(&g.lock);
}

// How loud the song on the live deck or the waiting one is made, before anything else.
void bc_audio_level(bool waiting, float gain) {
    if (!g.ready || !(gain >= 0) || gain > 4) return;
    ma_mutex_lock(&g.lock);
    int which = waiting ? !g.live : g.live;
    g.level[which] = gain;
    if (waiting || !g.playing) g.leveled[which] = gain;
    ma_mutex_unlock(&g.lock);
}

// How fast songs go, from a half to two at the same pitch, and whether silences are left out.
void bc_audio_pace(double speed, bool skip) {
    if (!g.ready || !(speed >= 0.5) || !(speed <= 2)) return;
    ma_mutex_lock(&g.lock);
    g.speed = speed;
    g.skip = skip;
    ma_mutex_unlock(&g.lock);
}

// Whether the sound is made wider.
void bc_audio_widen(bool wide) {
    if (!g.ready) return;
    ma_mutex_lock(&g.lock);
    room.on = wide;
    ma_mutex_unlock(&g.lock);
}

// Where the live song is, how long it is, and how many handovers there have been. Bit 0 is
// playing, bit 1 is ended, bit 2 is a handover armed, bit 3 is waiting for more to arrive, bit 4
// is a live broadcast, bit 5 is a DAC there for songs to go to as they are.
uint32_t bc_audio_state(double *position, double *duration, uint32_t *handovers) {
    *position = *duration = 0;
    *handovers = 0;
    if (!g.ready) return 0;
    ma_mutex_lock(&g.lock);
    Deck *d = &g.deck[g.live];
    double held = exact.mode == USUAL ? unheard() : 0;
    *position = (double)d->at > held ? ((double)d->at - held) / RATE : 0;
    *duration = (double)d->frames / RATE;
    *handovers = g.handovers;
    uint32_t bits = (g.playing ? 1u : 0) | (g.ended ? 2u : 0) | (g.mix.armed ? 4u : 0) | (g.playing && stalls(d) ? 8u : 0) | (d->live ? 16u : 0) | (exact.ready ? 32u : 0);
    ma_mutex_unlock(&g.lock);
    return bits;
}

// What the song on the live deck is, for the curious: its kind, rate, channels and bits, and how the sound leaves: at which rate, to
// how many channels, and how many frames the output keeps. 0 for what isn't known. The kinds are in `bitchord.audio.Kind`.
void bc_audio_facts(uint32_t *out, size_t n) {
    uint32_t f[7] = {0};
    if (g.ready) {
        ma_mutex_lock(&g.lock);
        const Deck *d = &g.deck[g.live];
        if (d->stream || d->live) {
            // Opus always comes out at 48 kHz.
            f[0] = d->stream ? 6 : 8;
            f[1] = d->stream ? RATE : 0;
            f[2] = d->stream ? 2 : 0;
        } else if (d->packed) {
            const Packed *p = d->packed;
            f[0] = p->opus ? 6 : p->vorbis ? 7 : p->alac ? 5 : p->dolby ? 9 : 4;
            f[1] = p->opus ? RATE : p->alac ? p->alac->rate : p->rate;
            f[2] = p->opus ? 2 : p->alac ? p->alac->channels : p->channels;
            f[3] = p->alac ? p->alac->bits : 0;
        } else if (d->decoder) {
            ma_decoder *c = d->decoder;
            ma_uint32 channels = 0, rate = 0;
            ma_data_source_get_data_format(c->pBackend, NULL, &channels, &rate, NULL, 0);
            f[1] = rate;
            f[2] = channels;
            if (c->pBackendVTable == &g_ma_decoding_backend_vtable_flac) { f[0] = 1; f[3] = ((ma_flac *)c->pBackend)->dr->bitsPerSample; }
            else if (c->pBackendVTable == &g_ma_decoding_backend_vtable_wav) { f[0] = 2; f[3] = ((ma_wav *)c->pBackend)->dr.bitsPerSample; }
            else f[0] = 3;
        }
        if (g.has_device) {
            f[4] = g.device.playback.internalSampleRate;
            f[5] = g.device.playback.internalChannels;
            f[6] = g.device.playback.internalPeriodSizeInFrames * g.device.playback.internalPeriods;
        }
        ma_mutex_unlock(&g.lock);
    }
    for (size_t i = 0; i < n; i++) out[i] = i < 7 ? f[i] : 0;
}

#ifdef __SSE2__
#include <xmmintrin.h>
#endif
#include "onnx.h"
// The folder this program is in, with a slash at its end: its length, 0 when it isn't known.
uint32_t bc_audio_home(uint8_t *out, size_t cap) {
    return cap && beside_program((char *)out, cap, "") ? (uint32_t)strlen((char *)out) : 0;
}
#include "door.h"
#include "hear.h"

// Studying a song takes a second or a few, so it has a thread of its own, for one song at a time.
static struct {
    atomic_int state;  // 0 is free, 1 at work, 2 done
    uint32_t part;     // 0 measures all of it; the models hear its opening, 1, or its ending, 2
    atomic_bool drop;
    ma_decoder *decoder;
    Packed *packed;
    Stream *stream;
    double *found;
    size_t len;
} study;

static uint32_t study_next(void *unused, float *out, uint32_t n) {
    (void)unused;
    ma_uint64 got = 0;
    if (study.stream) got = stream_read(study.stream, out, n);
    else if (study.packed) got = packed_read(study.packed, out, n);
    else ma_decoder_read_pcm_frames(study.decoder, out, n, &got);
    return (uint32_t)got;
}
static void study_close(void) {
    if (study.decoder) { ma_decoder_uninit(study.decoder); free(study.decoder); }
    packed_free(study.packed);
    stream_free(study.stream);
    study.decoder = NULL;
    study.packed = NULL;
    study.stream = NULL;
}

static double *study_measure(size_t *len) {
    // Four samples become one, after what the slower rate has no room for is taken out.
    enum { TAPS = 48, BLOCK = 4096 };
    float taps[TAPS], *in = malloc((BLOCK + TAPS) * 2 * sizeof *in), *mono = NULL;
    double all = 0;
    for (int i = 0; i < TAPS; i++) {
        double t = i - (TAPS - 1) / 2.0, x = 2 * STUDY_PI * 5000 / RATE * t;
        taps[i] = (float)(sin(x) / x * (0.5 - 0.5 * cos(2 * STUDY_PI * (i + 0.5) / TAPS)));
        all += taps[i];
    }
    size_t n = 0, cap = 0;
    const size_t most = (size_t)STUDY_MOST * STUDY_RATE;
    if (in) memset(in, 0, TAPS * 2 * sizeof *in);
    bool whole = false;
    while (in && n < most) {
        uint32_t got = study_next(NULL, in + TAPS * 2, BLOCK);
        if (n + BLOCK / 4 > cap) {
            cap = cap ? cap * 2 : (size_t)240 * STUDY_RATE;
            float *more = realloc(mono, cap * sizeof *mono);
            if (!more) { n = 0; break; }
            mono = more;
        }
        for (uint32_t at = 0; at + 4 <= got; at += 4) {
            float sum = 0;
            const float *p = in + (at + 4) * 2;
            for (int i = 0; i < TAPS; i++) sum += (p[i * 2] + p[i * 2 + 1]) * taps[i];
            mono[n++] = sum / (float)all * 0.5f;
        }
        if (got < BLOCK) { whole = !study.stream || !study.stream->stalled; break; }
        memmove(in, in + BLOCK * 2, TAPS * 2 * sizeof *in);
    }
    double *found = n >= STUDY_RATE ? study_run(mono, n, whole, len) : NULL;
    free(in);
    free(mono);
    return found;
}

// The models' part. A song too short for an opening and an ending of its own is heard whole, once.
static double *study_hear(size_t *len) {
    if (!hear_pretend.on && !ort_ready()) return NULL;
    step_back();
    ma_uint64 frames = 0;
    if (study.stream) frames = (ma_uint64)(study.stream->seconds * RATE);
    else if (study.packed) frames = study.packed->frames;
    else ma_decoder_get_length_in_pcm_frames(study.decoder, &frames);
    const uint64_t all = frames * HEAR_UP / HEAR_DOWN;
    if (all < HEAR_LEAST || all > (uint64_t)STUDY_MOST * HEAR_RATE) return NULL;
    uint64_t head = HEAR_HEADS * HEAR_SPAN - (HEAR_HEADS - 1) * HEAR_OVERLAP, tail = HEAR_TAILS * HEAR_SPAN - (HEAR_TAILS - 1) * HEAR_OVERLAP;
    if (head > all) head = all;
    tail = tail > all ? 0 : all - tail;
    const bool both = tail <= head;
    uint64_t from = study.part == 2 && !both ? tail * HEAR_DOWN / HEAR_UP : 0, to = both || study.part == 2 ? all : head;
    if (from && study.stream) stream_seek(study.stream, from);
    else if (from && study.packed) packed_seek(study.packed, from);
    else if (from && ma_decoder_seek_to_pcm_frame(study.decoder, from) != MA_SUCCESS) return NULL;
    const double start = (double)from / RATE;
    Piece p = { .room = (size_t)(to - (from ? tail : 0)) };
    p.s = malloc(p.room * 2 * sizeof *p.s);
    double *found = NULL;
    if (p.s && piece_read(&p, study_next, NULL, &study.drop) && p.n >= HEAR_LEAST) {
        const bool stalled = study.stream && study.stream->stalled;
        study_close();
        // Of a song that is still arriving there may be less: enough to come in on, but not all of the opening.
        int parts = stalled ? HEARD_SOME : both ? HEARD_HEAD | HEARD_TAIL : study.part == 2 ? HEARD_TAIL : HEARD_HEAD;
        found = hear_run(&p, start, (double)frames / RATE, parts, (double)head / HEAR_RATE, (double)tail / HEAR_RATE, &study.drop, len);
    }
    free(p.s);
    return found;
}

static void study_work(void) {
#ifdef __SSE2__
    // Numbers next to nothing, as filters have them in silence, count as nothing: they'd take twenty times as long.
    _mm_setcsr(_mm_getcsr() | 0x8040);
#endif
    study.found = study.part ? study_hear(&study.len) : study_measure(&study.len);
    study_close();
    atomic_store(&study.state, 2);
}
static ma_thread_result MA_THREADCALL study_thread(void *data) { (void)data; study_work(); return (ma_thread_result)0; }

// Starts studying a file, or, with no path, what is here of a stream. False when it can't, or when
// another is under way. `part` is for `study.part`.
bool bc_audio_study(const uint8_t *path, size_t len, uint32_t stream, uint32_t part) {
    if (!g.ready || part > 2 || atomic_load(&study.state)) return false;
    study.part = part;
    atomic_store(&study.drop, false);
    if (len) {
        study.stream = open_webm(path, len);
        if (!study.stream) study.packed = open_packed(path, len);
        if (study.packed) packed_seek(study.packed, 0);
        else if (!study.stream) study.decoder = open_file(path, len);
    } else {
        Stream *s = find_stream(stream);
        if (s && s->open) study.stream = stream_share(s);
    }
    if (!study.stream && !study.packed && !study.decoder) return false;
    atomic_store(&study.state, 1);
    ma_thread t;
    if (ma_thread_create(&t, ma_thread_priority_low, 0, study_thread, NULL, NULL) != MA_SUCCESS) {
        study_close();
        atomic_store(&study.state, 0);
        return false;
    }
#ifndef MA_WIN32
    pthread_detach(t);
#else
    CloseHandle(t);
#endif
    return true;
}

// How many numbers came of it: 0 when nothing did, -1 while it is under way.
int64_t bc_audio_studied(void) {
    if (atomic_load(&study.state) != 2) return -1;
    return study.found ? (int64_t)study.len : 0;
}

// Copies them out, and is ready for another.
void bc_audio_study_take(double *out, size_t len) {
    if (atomic_load(&study.state) != 2) return;
    if (study.found && len == study.len) memcpy(out, study.found, len * sizeof *out);
    free(study.found);
    study.found = NULL;
    atomic_store(&study.state, 0);
}

// Has the models leave the song they are hearing. It is done soon after, with nothing.
void bc_audio_study_drop(void) { atomic_store(&study.drop, true); }

// Whether the models can hear a song: 0 when they or their library aren't there, as far as is known, 1 when they can, and 2
// when the device is too warm just now, or has karaoke to do.
uint32_t bc_audio_hears(void) { return hear_pretend.on ? 1 : atomic_load(&ort.gone) ? 0 : too_warm() || sing.on ? 2 : 1; }
void bc_audio_hear_pretend(double bpm, double first, double voice) {
    hear_pretend.on = bpm > 0;
    hear_pretend.bpm = bpm;
    hear_pretend.first = first;
    hear_pretend.voice = voice;
}

#include "sing.h"
#include "cut.h"

// Renders without a device, for tests: `n` is samples, two to a frame.
void bc_audio_render(float *out, size_t n) {
    if (!g.ready || g.has_device) return;
    render(out, (uint32_t)(n / 2));
    cast_take(out, (uint32_t)(n / 2));
}
#endif
