// Bit-perfect sound: a song's own samples to a DAC that is opened at their rate and depth, with nothing between. The
// volume, the equalizer, levelling, speed, mixes and the rest of `render` have no part in it, and no mixer of the
// system's does. While a DAC has the sound, the usual output is closed; a song the DAC can't take goes the usual way.
//
// `exact_settle` decides all of that on the window's thread. The output's own thread only reads.
#ifndef _WIN32
#include <unistd.h>
#endif

enum { DAC_OPEN, DAC_BUSY, DAC_UNFIT, DAC_FAILED, DAC_DENIED };
// A way to a DAC. All but its own thread's `bc_audio_exact_pull` is called on the window's thread.
typedef struct {
    // The DAC there is now, and the length of its name, or 0.
    uint32_t (*find)(char *name, size_t cap);
    // Opens it for two sides at just this rate and at least so many bits, or, for 0, as many as it has. One of the
    // above. Its bits, and the frames it holds before they are heard. It pulls from then on.
    int (*open)(uint32_t rate, uint32_t bits, uint32_t *has, uint32_t *late);
    void (*close)(void);
} Dac;

// What there is to say of it: `Why` in audio.blood.
enum { WHY_OFF, WHY_NO_DAC, WHY_PLAYS, WHY_WAITS, WHY_COMING, WHY_BUSY, WHY_UNFIT, WHY_SOURCE, WHY_SPEAKER, WHY_ELSEWHERE, WHY_FAILED, WHY_DENIED };
enum { REFUSALS = 16 };
static struct {
    const Dac *dac;
    char name[128];
    uint32_t named;
    bool there, parked, gone;  // it is plugged in; another output was chosen; it was pulled out of the playing song
    int why;
    uint32_t asked_rate, asked_bits;  // what the DAC would not take
    struct { uint32_t rate, bits; int why; double at; } refused[REFUSALS];
    uint32_t n_refused;
    double looked, idle, busy, again, held;
    bool waited;               // for a busy one, for as long as is worth it
    _Atomic int lost;
} dac;

static double exact_now(void) {
    static ma_timer t;
    static bool runs;
    if (!runs) { ma_timer_init(&t); runs = true; }
    return ma_timer_get_time_in_seconds(&t) + 1;
}

static bool exact_takes(const Plain *p) {
    return exact.open && p->rate == exact.rate && p->bits <= exact.bits && (p->bits || exact.bits >= 24 || exact.deepest);
}

// The song is over and everything of it has been heard.
static void exact_over(void) {
    exact.ending = false;
    // The next one needs the DAC anew. The window's thread sees to it.
    if (g.mix.armed) { exact.turn = true; exact.mode = HOLD; return; }
    g.playing = false;
    g.ended = true;
}

// The next `n` frames for the DAC, as it was opened.
static void exact_render(uint8_t *out, uint32_t n, uint32_t bits) {
    int32_t whole[CHUNK * 2];
    uint32_t wide = bits / 8;
    ma_mutex_lock(&g.lock);
    // It has only just been opened.
    if (!exact.open || bits != exact.bits) { memset(out, 0, (size_t)n * 2 * wide); n = 0; }
    while (n) {
        uint32_t some = n < CHUNK ? n : CHUNK, got = 0;
        Deck *d = &g.deck[g.live];
        if (exact.mode == EXACT && g.playing && !exact.ending && d->plain && exact_takes(d->plain)) {
            got = plain_read(d->plain, whole, some, exact.bits);
            d->at = scaled(d->plain->at, RATE, d->plain->rate);
            if (got < some && !stalls(d)) {
                Deck *next = &g.deck[!g.live];
                if (g.mix.armed && next->plain && exact_takes(next->plain)) {
                    // Without a gap. The rest of this piece is the next song's.
                    hand_over();
                    echo.left = 0;
                    if (!got) continue;
                    some = got;
                } else {
                    exact.ending = true;
                    exact.tail = exact.late;
                }
            }
        } else if (exact.ending && g.playing) {
            exact.tail -= some < exact.tail ? some : exact.tail;
            if (!exact.tail) exact_over();
        }
        for (uint32_t i = 0; i < got * 2; i++, out += wide) {
            uint32_t v = (uint32_t)whole[i] >> (32 - exact.bits);
            for (uint32_t b = 0; b < wide; b++) out[b] = (uint8_t)(v >> (b * 8));
        }
        memset(out, 0, (some - got) * 2 * wide);
        out += (some - got) * 2 * wide;
        n -= some;
    }
    ma_mutex_unlock(&g.lock);
}

// For a DAC that is not miniaudio's: `frames` of `bits` into `out`, two sides, low byte first.
void bc_audio_exact_pull(void *out, uint32_t frames, uint32_t bits) { exact_render(out, frames, bits); }
// It stopped by itself: it was pulled out, or taken away.
void bc_audio_exact_lost(void) { atomic_store(&dac.lost, 1); }

// How a system wants samples: so many bits of the song, in so many bytes, with so much room above them, or as a float.
typedef struct { uint32_t bits, wide, down, real; } Laid;
// The next `frames` for the DAC, laid down like that. What is below the bits is 0.
[[maybe_unused]] static void exact_lay(void *to, uint32_t frames, Laid l) {
    uint8_t *out = to, piece[CHUNK * 8];
    uint32_t each = l.bits / 8;
    if (each == l.wide && !l.down && !l.real) { exact_render(out, frames, l.bits); return; }
    for (uint32_t n; frames; frames -= n) {
        n = frames < CHUNK ? frames : CHUNK;
        exact_render(piece, n, l.bits);
        for (uint32_t i = 0; i < n * 2; i++, out += l.wide) {
            uint32_t v = 0;
            for (uint32_t b = 0; b < each; b++) v |= (uint32_t)piece[i * each + b] << (32 - l.bits + b * 8);
            if (l.real) { float x = (float)(int32_t)v / 2147483648.0f; memcpy(out, &x, sizeof x); continue; }
            v = (uint32_t)((int32_t)v >> l.down);
            for (uint32_t b = 0; b < l.wide; b++) out[b] = (uint8_t)(v >> (32 - l.wide * 8 + b * 8));
        }
    }
}

#if defined(__linux__) && !defined(__ANDROID__)
// ALSA's own way to the hardware, "hw:", which neither mixes nor resamples and has one user at a time.
static struct { ma_context context; ma_device device; bool has_context; ma_device_id id; } alsa;

static void on_exact(ma_device *d, void *out, const void *in, ma_uint32 frames) { (void)in; exact_render(out, frames, ma_get_bytes_per_sample(d->playback.format) * 8); }
static void on_exact_news(const ma_device_notification *n) { if (n->type == ma_device_notification_type_stopped) bc_audio_exact_lost(); }

// The first card on USB, or the one BITCHORD_DAC names, as "hw:2,0".
static uint32_t alsa_find(char *name, size_t cap) {
    const char *own = getenv("BITCHORD_DAC");
    memset(&alsa.id, 0, sizeof alsa.id);
    if (own && *own) {
        // "hw:1,0" and "hw:D10" are cards that can be pulled out. Other names are taken at their word.
        if (!strncmp(own, "hw:", 3)) {
            const char *card = own + (strncmp(own, "hw:CARD=", 8) ? 3 : 8);
            char path[96];
            snprintf(path, sizeof path, "/proc/asound/%s%.*s", *card >= '0' && *card <= '9' ? "card" : "", (int)strcspn(card, ","), card);
            if (access(path, F_OK)) return 0;
        }
        snprintf(alsa.id.alsa, sizeof alsa.id.alsa, "%s", own);
        snprintf(name, cap, "%s", own);
        return (uint32_t)strlen(name);
    }
    for (int card = 0; card < 32; card++) for (int part = 0; part < 8; part++) {
        char path[64], line[256];
        snprintf(path, sizeof path, "/proc/asound/card%d/usbid", card);
        if (access(path, F_OK)) break;
        snprintf(path, sizeof path, "/proc/asound/card%d/pcm%dp", card, part);
        if (access(path, F_OK)) continue;
        snprintf(alsa.id.alsa, sizeof alsa.id.alsa, "hw:%d,%d", card, part);
        snprintf(name, cap, "USB audio");
        // " 1 [D10            ]: USB-Audio - Topping D10"
        FILE *f = fopen("/proc/asound/cards", "r");
        while (f && fgets(line, sizeof line, f)) {
            char *end, *dash = strstr(line, "]: ");
            if (strtol(line, &end, 10) != card || end == line || !dash || !(dash = strstr(dash, " - "))) continue;
            dash[strcspn(dash, "\n")] = 0;
            if (dash[3]) snprintf(name, cap, "%s", dash + 3);
            break;
        }
        if (f) fclose(f);
        return (uint32_t)strlen(name);
    }
    return 0;
}

static int alsa_open(uint32_t rate, uint32_t bits, uint32_t *has, uint32_t *late) {
    if (!alsa.has_context) {
        ma_backend only = ma_backend_alsa;
        if (ma_context_init(&only, 1, NULL, &alsa.context) != MA_SUCCESS) return DAC_FAILED;
        alsa.has_context = true;
    }
    static const struct { uint32_t bits; ma_format format; } all[] = { {16, ma_format_s16}, {24, ma_format_s24}, {32, ma_format_s32} }, deep[] = { {24, ma_format_s24}, {32, ma_format_s32}, {16, ma_format_s16} };
    for (int i = 0; i < 3; i++) {
        uint32_t n = bits ? all[i].bits : deep[i].bits;
        if (n < bits) continue;
        ma_device_config c = ma_device_config_init(ma_device_type_playback);
        c.playback.format = bits ? all[i].format : deep[i].format;
        c.playback.channels = 2;
        c.playback.pDeviceID = &alsa.id;
        c.playback.shareMode = ma_share_mode_exclusive;
        c.sampleRate = rate;
        c.periodSizeInMilliseconds = 40;
        c.alsa.noAutoFormat = c.alsa.noAutoChannels = c.alsa.noAutoResample = true;
        c.dataCallback = on_exact;
        c.notificationCallback = on_exact_news;
        ma_result r = ma_device_init(&alsa.context, &c, &alsa.device);
        if (r == MA_BUSY) return DAC_BUSY;
        if (r == MA_ACCESS_DENIED || r == MA_DOES_NOT_EXIST || r == MA_NO_DEVICE) return DAC_FAILED;
        if (r != MA_SUCCESS) continue;
        // miniaudio would make anything of anything. Here it has to be the very same.
        ma_device *d = &alsa.device;
        bool same = d->playback.internalFormat == c.playback.format && d->playback.internalChannels == 2 && d->playback.internalSampleRate == rate && d->playback.converter.isPassthrough;
        if (same && ma_device_start(d) == MA_SUCCESS) {
            *has = n;
            *late = d->playback.internalPeriodSizeInFrames * (d->playback.internalPeriods + 1);
            return DAC_OPEN;
        }
        ma_device_uninit(d);
    }
    return DAC_UNFIT;
}
static void alsa_close(void) { ma_device_uninit(&alsa.device); }
static const Dac alsa_dac = { alsa_find, alsa_open, alsa_close };
#define OWN_DAC &alsa_dac
#elif defined(MA_WIN32_DESKTOP)
#include "exact_windows.h"
#define OWN_DAC &was_dac
#elif defined(MA_APPLE_DESKTOP)
#include "exact_mac.h"
#define OWN_DAC hal_way()
#else
// An iPhone gives no app a DAC of its own: the README says what is missing.
#define OWN_DAC NULL
#endif

// The shell knows a way that is not in here: android/dac.h.
void bc_audio_exact_way(const Dac *way) { dac.dac = way; dac.looked = 0; }
bool bc_audio_exact_can(void) {
    if (!dac.dac) dac.dac = OWN_DAC;
    return dac.dac;
}

static void exact_close(void) {
    if (!exact.open) return;
    dac.dac->close();
    ma_mutex_lock(&g.lock);
    exact.open = exact.ending = false;
    ma_mutex_unlock(&g.lock);
    // That it stopped is no news.
    atomic_store(&dac.lost, 0);
}
static void usual_close(void) {
    if (g.has_device) { ma_device_uninit(&g.device); g.has_device = false; }
}

// Everything goes the usual way again, from where it is.
static void exact_leave(bool sound) {
    exact_close();
    ma_mutex_lock(&g.lock);
    if (exact.mode != USUAL) {
        exact.mode = USUAL;
        for (int i = 0; i < 2; i++) if (g.deck[i].plain) deck_seek(i, g.deck[i].at);
        pace_flush();
        // The volume comes in from nothing.
        g.heard = 0;
    }
    ma_mutex_unlock(&g.lock);
    static double again;
    double now = exact_now();
    if (!sound || !g.has_context || g.has_device || now < again) return;
    again = now + 2;
    if (!start_device(&g.context, g.has_chosen ? &g.chosen : NULL)) start_device(&g.context, NULL);
    if (g.has_device) again = 0;
}

// Gets a deck its song's own samples, once.
static Plain *exact_plain(int which) {
    Deck *d = &g.deck[which];
    if (d->plain || d->no_plain) return d->plain;
    Plain *p = d->path ? plain_open(d->path) : NULL;
    ma_mutex_lock(&g.lock);
    if (!p && (d->packed || d->stream)) {
        p = plain_borrow(d->packed, d->stream);
        // It lost its place.
        if (exact.mode == USUAL && !(p && p->opus)) deck_seek(which, d->at);
    }
    if (p && exact.mode != USUAL) plain_seek(p, scaled(d->at, p->rate, RATE));
    d->plain = p;
    d->no_plain = !p;
    ma_mutex_unlock(&g.lock);
    return p;
}

static void exact_look(double now) {
    if (now - dac.looked < 1) return;
    dac.looked = now;
    char name[sizeof dac.name] = "";
    uint32_t n = bc_audio_exact_can() ? dac.dac->find(name, sizeof name) : 0;
    if (n && (n != dac.named || memcmp(name, dac.name, n))) { memcpy(dac.name, name, sizeof name); dac.named = n; dac.n_refused = 0; }
    // What it would not do before it may do now that it was plugged in again.
    if (n && !dac.there) dac.n_refused = 0;
    dac.there = n;
}

enum { FORGIVEN_S = 30, START_S = 3 };
static void exact_forget(const Plain *p, double before) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < dac.n_refused; i++)
        if (dac.refused[i].rate != p->rate || dac.refused[i].bits != p->bits || dac.refused[i].why == WHY_UNFIT || dac.refused[i].at > before) dac.refused[n++] = dac.refused[i];
    dac.n_refused = n;
}
static void exact_refuse(const Plain *p, int why) {
    exact_forget(p, exact_now());
    if (dac.n_refused == REFUSALS) memmove(dac.refused, dac.refused + 1, --dac.n_refused * sizeof *dac.refused);
    dac.refused[dac.n_refused].rate = p->rate;
    dac.refused[dac.n_refused].bits = p->bits;
    dac.refused[dac.n_refused].at = exact_now();
    dac.refused[dac.n_refused++].why = why;
}
static int exact_refused(const Plain *p) {
    for (uint32_t i = 0; i < dac.n_refused; i++) if (dac.refused[i].rate == p->rate && dac.refused[i].bits == p->bits) return dac.refused[i].why;
    return 0;
}

// Brings the output in line with the song, the setting and what is plugged in. Called often while a song plays, and
// for a while after.
static void exact_settle(void) {
    if (!g.ready || (!exact.wanted && exact.mode == USUAL && !exact.open)) return;
    double now = exact_now();
    bool lost = atomic_exchange(&dac.lost, 0) && exact.open;
    if (lost) {
        exact_close();
        dac.looked = 0;
    }
    if (exact.wanted) exact_look(now);
    ma_mutex_lock(&g.lock);
    if (lost && !dac.there) {
        // The music doesn't go on out loud by itself.
        dac.gone = g.playing;
        g.playing = false;
    }
    exact.ready = exact.wanted && dac.there && !dac.parked && !atomic_load(&cast.on);
    if (exact.turn) {
        exact.turn = false;
        if (g.mix.armed) { hand_over(); echo.left = 0; }
        else { exact.mode = EXACT; g.playing = false; g.ended = true; }
    }
    int live = g.live;
    Deck *d = &g.deck[live];
    // Being busy or failing passes. A song's start is the time to try again, not its middle.
    if (d->plain && d->at < RATE * START_S) exact_forget(d->plain, now - FORGIVEN_S);
    // A song that the DAC doesn't get is played like any other, mixes and all.
    if (d->no_plain || (d->plain && exact_refused(d->plain))) exact.ready = false;
    bool ready = exact.wanted && dac.there && !dac.parked && !atomic_load(&cast.on);
    bool playing = g.playing, waits = exact.mode == HOLD && exact.tail && g.has_device;
    ma_mutex_unlock(&g.lock);
    if (lost && dac.there && d->plain) exact_refuse(d->plain, WHY_FAILED);
    dac.why = !exact.wanted ? WHY_OFF : !dac.there ? WHY_NO_DAC : atomic_load(&cast.on) ? WHY_SPEAKER : dac.parked ? WHY_ELSEWHERE : WHY_WAITS;
    if (!exact.wanted) { exact_leave(true); return; }
    if (!playing) {
        dac.busy = 0;
        // Out of the way, so that the DAC is free when it is wanted; and after a while it is free for others.
        if (ready) usual_close();
        if (!exact.open) dac.idle = 0;
        else if (!dac.idle) dac.idle = now;
        else if (now - dac.idle > 3) exact_close();
        return;
    }
    dac.idle = 0;
    if (!ready) { exact_leave(true); return; }
    // The last of the song before is still on its way out.
    if (!waits) dac.held = 0;
    else if (!dac.held) { dac.held = now; return; }
    else if (now - dac.held < 1) return;
    if (!on_deck(d)) return;
    Plain *p = exact_plain(live);
    int no = p ? exact_refused(p) : WHY_SOURCE;
    if (p) { dac.asked_rate = p->rate; dac.asked_bits = p->bits; }
    if (no) {
        ma_mutex_lock(&g.lock);
        exact.ready = false;
        ma_mutex_unlock(&g.lock);
        dac.why = no;
        exact_leave(true);
        return;
    }
    if (!exact.open || !exact_takes(p)) {
        if (now < dac.again) { dac.why = WHY_COMING; return; }
        ma_mutex_lock(&g.lock);
        if (exact.mode == USUAL) {
            double held = unheard();
            d->at = (double)d->at > held ? d->at - (uint64_t)held : 0;
            exact.mode = HOLD;
        }
        ma_mutex_unlock(&g.lock);
        exact_close();
        usual_close();
        uint32_t has = 0, late = 0;
        exact.rate = p->rate;
        int r = dac.dac->open(p->rate, p->bits, &has, &late);
        // The system's own mixer holds on to it for some seconds after the last sound went there.
        if (r == DAC_BUSY) {
            if (!dac.busy) dac.busy = now;
            if (!dac.waited && now - dac.busy < 10) { dac.again = now + 0.5; dac.why = WHY_COMING; return; }
        }
        dac.busy = dac.again = 0;
        dac.waited = r == DAC_BUSY;
        if (r != DAC_OPEN) {
            exact_refuse(p, dac.why = r == DAC_BUSY ? WHY_BUSY : r == DAC_UNFIT ? WHY_UNFIT : r == DAC_DENIED ? WHY_DENIED : WHY_FAILED);
            ma_mutex_lock(&g.lock);
            exact.ready = false;
            ma_mutex_unlock(&g.lock);
            exact_leave(true);
            return;
        }
        ma_mutex_lock(&g.lock);
        exact.bits = has;
        exact.late = late;
        exact.deepest = !p->bits;
        exact.open = true;
        ma_mutex_unlock(&g.lock);
    }
    dac.why = WHY_PLAYS;
    ma_mutex_lock(&g.lock);
    if (exact.mode != EXACT) {
        plain_seek(p, scaled(d->at, p->rate, RATE));
        exact.mode = EXACT;
        exact.tail = 0;
        // Nothing stretched is left over.
        stretch_start(&g.stretch[live], 1, d->at);
        cut_reset(&cuts[live], d->at);
    }
    bool next = g.live == live && on_deck(&g.deck[!live]);
    ma_mutex_unlock(&g.lock);
    if (next) exact_plain(!live);
}

// Whether songs go to a DAC as they are, when there is one. Also lets go of an output chosen since.
void bc_audio_exact_set(bool on) {
    bool was = exact.wanted;
    exact.wanted = on;
    dac.parked = dac.gone = false;
    dac.n_refused = 0;
    dac.looked = dac.busy = dac.again = 0;
    exact_settle();
    if (!on && was) exact_leave(true);
}
void bc_audio_exact_tend(void) { exact_settle(); }
// The app is about to end: the DAC goes back as it was. The song stops there, and nothing else is opened.
void bc_audio_exact_quit(void) {
    if (!g.ready) return;
    ma_mutex_lock(&g.lock);
    if (exact.mode != USUAL) g.playing = false;
    ma_mutex_unlock(&g.lock);
    exact_close();
}

// Another output was chosen by hand.
static void exact_park(void) {
    if (!exact.wanted) return;
    dac.parked = true;
    ma_mutex_lock(&g.lock);
    exact.ready = false;
    ma_mutex_unlock(&g.lock);
    exact_leave(false);
}

// What it does now, and the length of the DAC's name: why, the rate, the DAC's bits, the song's own bits, and then bit
// 0 for a DAC that is there, bit 1 for more to see to though nothing plays, and bit 2 for one that was pulled out of a song.
uint32_t bc_audio_exact_state(uint32_t *out, size_t n, uint8_t *name, size_t cap) {
    if (n < 5) return 0;
    memset(out, 0, n * sizeof *out);
    if (!exact.wanted) return 0;
    out[0] = (uint32_t)dac.why;
    out[1] = dac.why == WHY_PLAYS ? exact.rate : dac.asked_rate;
    out[2] = dac.why == WHY_PLAYS ? exact.bits : 0;
    out[3] = dac.asked_bits;
    out[4] = (dac.there ? 1u : 0) | (exact.open ? 2u : 0) | (dac.gone ? 4u : 0);
    dac.gone = false;
    uint32_t len = dac.named < cap ? dac.named : (uint32_t)cap;
    memcpy(name, dac.name, len);
    return len;
}

// A DAC that isn't there, for tests: it takes up to `rate` and `bits`, and a test pulls from it. 0 has it pulled out.
static uint32_t pretend_rate, pretend_bits;
static uint32_t pretend_find(char *name, size_t cap) { return pretend_rate ? (uint32_t)snprintf(name, cap, "Test DAC") : 0; }
static int pretend_open(uint32_t rate, uint32_t bits, uint32_t *has, uint32_t *late) {
    if (rate > pretend_rate || bits > pretend_bits) return DAC_UNFIT;
    *has = !bits ? pretend_bits : bits <= 16 ? 16 : bits <= 24 ? 24 : 32;
    *late = 64;
    return DAC_OPEN;
}
static void pretend_close(void) {}
static const Dac pretend_dac = { pretend_find, pretend_open, pretend_close };
void bc_audio_exact_pretend(uint32_t rate, uint32_t bits) {
    if (dac.dac == &pretend_dac && !rate) bc_audio_exact_lost();
    pretend_rate = rate;
    pretend_bits = bits;
    dac.dac = &pretend_dac;
    dac.looked = 0;
}
// What it would play next: frames, for as many as `out` has room for. 0 while it is closed.
uint32_t bc_audio_exact_take(uint8_t *out, size_t len) {
    if (!exact.open || dac.dac != &pretend_dac) return 0;
    uint32_t n = (uint32_t)(len / (exact.bits / 8 * 2));
    exact_render(out, n, exact.bits);
    return n;
}
