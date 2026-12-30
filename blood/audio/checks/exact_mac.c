// `exact_mac.h` against a Mac that isn't there: which format it picks, how samples lie in it, and that everything is
// given back, also after a crash. What Apple's own code does with the calls it can't show. See run.sh.
#include "../player.c"
#include "../exact_mac.h"
#include "songs.h"
#include <sys/wait.h>

// CoreFoundation, as far as it goes here. Nothing is ever freed, but counted.
struct Thing { int kind; long n; char at[256]; };
static int kept;
const CFStringRef kCFPreferencesCurrentApplication = NULL;
static struct Thing *thing(int kind, const void *b, long n) { struct Thing *t = calloc(1, sizeof *t); t->kind = kind; t->n = n; memcpy(t->at, b, (size_t)n); return t; }
CFStringRef fake_string(const char *s) { return thing(1, s, (long)strlen(s)); }
void CFRelease(CFTypeRef t) { (void)t; kept--; }
Boolean CFEqual(CFTypeRef a, CFTypeRef b) { const struct Thing *x = a, *y = b; return x->kind == y->kind && x->n == y->n && !memcmp(x->at, y->at, (size_t)x->n); }
CFTypeID CFGetTypeID(CFTypeRef t) { return (CFTypeID)((const struct Thing *)t)->kind; }
CFTypeID CFStringGetTypeID(void) { return 1; }
CFTypeID CFDataGetTypeID(void) { return 2; }
Boolean CFStringGetCString(CFStringRef s, char *out, CFIndex cap, uint32_t e) { (void)e; if (s->n >= cap) return false; memcpy(out, s->at, (size_t)s->n + 1); return true; }
CFDataRef CFDataCreate(CFAllocatorRef a, const UInt8 *b, CFIndex n) { (void)a; kept++; return thing(2, b, n); }
CFIndex CFDataGetLength(CFDataRef d) { return d->n; }
void CFDataGetBytes(CFDataRef d, CFRange r, UInt8 *out) { memcpy(out, d->at + r.location, (size_t)r.length); }
static struct { struct Thing key; const struct Thing *is; } notes[2];
void CFPreferencesSetAppValue(CFStringRef k, CFTypeRef v, CFStringRef app) { (void)app; int i = !strcmp(k->at, "dac"); notes[i].is = v ? thing(((const struct Thing *)v)->kind, ((const struct Thing *)v)->at, ((const struct Thing *)v)->n) : NULL; }
CFTypeRef CFPreferencesCopyAppValue(CFStringRef k, CFStringRef app) { (void)app; const struct Thing *t = notes[!strcmp(k->at, "dac")].is; if (t) kept++; return t; }
Boolean CFPreferencesAppSynchronize(CFStringRef app) { (void)app; return true; }

// The devices. Each has one stream, whose number is ten times its own.
typedef AudioStreamBasicDescription Form;
typedef struct {
    AudioObjectID id;
    const char *name;
    UInt32 way;
    bool dead, stuck, no_start;   // unplugged; keeps its format; won't run
    pid_t owner;
    Form is, to;
    int late;                     // looks until it is what it was told to be
    AudioStreamRangedDescription can[24];
    int n;
    AudioDeviceIOProc proc, runs;
} Fake;
static Fake fakes[2];
static AudioObjectID usual = 7;
static AudioObjectPropertyListenerProc tells;
static int listening;
static pthread_t io;

static Form form(double rate, uint32_t bits, uint32_t wide, UInt32 flags) { return (Form){ rate, kAudioFormatLinearPCM, flags, wide * 2, 1, wide * 2, 2, bits, 0 }; }
enum { WHOLE = kAudioFormatFlagIsSignedInteger, PACKED = kAudioFormatFlagIsPacked, UPPER = kAudioFormatFlagIsAlignedHigh, ALONE = kAudioFormatFlagIsNonMixable };
static void can(Fake *f, uint32_t bits, uint32_t wide, UInt32 flags) {
    static const double rates[] = {44100, 48000, 96000};
    for (int i = 0; i < 3; i++) f->can[f->n++] = (AudioStreamRangedDescription){ form(rates[i], bits, wide, flags), {rates[i], rates[i]} };
}
static Form virtual_of(const Fake *f) { return f->is.mFormatFlags & ALONE ? f->is : form(f->is.mSampleRate, 32, 4, kAudioFormatFlagIsFloat | PACKED); }

static Fake *find(AudioObjectID id) { for (int i = 0; i < 2; i++) if (fakes[i].id && (fakes[i].id == id || fakes[i].id * 10 == id)) return &fakes[i]; return NULL; }
#define GIVE(T, ...) do { T v_ = __VA_ARGS__; if (*n < sizeof v_) return '!siz'; memcpy(out, &v_, *n = sizeof v_); return 0; } while (0)
OSStatus AudioObjectGetPropertyData(AudioObjectID id, const AudioObjectPropertyAddress *a, UInt32 qn, const void *q, UInt32 *n, void *out) {
    (void)qn; (void)q;
    if (id == kAudioObjectSystemObject) {
        if (a->mSelector == kAudioHardwarePropertyDefaultOutputDevice) GIVE(UInt32, usual);
        UInt32 k = 0, all[2];
        for (int i = 0; i < 2; i++) if (fakes[i].id && !fakes[i].dead) all[k++] = fakes[i].id;
        memcpy(out, all, *n = k * 4);
        return 0;
    }
    Fake *f = find(id);
    if (!f || (f->dead && a->mSelector != kAudioDevicePropertyHogMode)) return '!obj';
    if (f->late && !--f->late) f->is = f->to;
    switch (a->mSelector) {
        case kAudioObjectPropertyName: kept++; GIVE(CFStringRef, fake_string(f->name));
        case kAudioDevicePropertyDeviceUID: kept++; GIVE(CFStringRef, fake_string(f->name));
        case kAudioDevicePropertyTransportType: GIVE(UInt32, f->way);
        case kAudioDevicePropertyDeviceIsAlive: GIVE(UInt32, 1);
        case kAudioDevicePropertyHogMode: GIVE(pid_t, f->owner);
        case kAudioDevicePropertyStreams: GIVE(UInt32, f->id * 10);
        case kAudioDevicePropertyNominalSampleRate: GIVE(Float64, f->is.mSampleRate);
        case kAudioDevicePropertyBufferFrameSize: GIVE(UInt32, 512);
        case kAudioDevicePropertySafetyOffset: GIVE(UInt32, 32);
        case kAudioDevicePropertyLatency: GIVE(UInt32, 16);
        case kAudioStreamPropertyPhysicalFormat: GIVE(Form, f->is);
        case kAudioStreamPropertyVirtualFormat: GIVE(Form, virtual_of(f));
        case kAudioStreamPropertyAvailablePhysicalFormats: memcpy(out, f->can, *n = (UInt32)f->n * sizeof *f->can); return 0;
    }
    return 'who?';
}
OSStatus AudioObjectGetPropertyDataSize(AudioObjectID id, const AudioObjectPropertyAddress *a, UInt32 qn, const void *q, UInt32 *n) {
    static char all[4096];
    *n = sizeof all;
    return AudioObjectGetPropertyData(id, a, qn, q, n, all);
}
OSStatus AudioObjectSetPropertyData(AudioObjectID id, const AudioObjectPropertyAddress *a, UInt32 qn, const void *q, UInt32 n, const void *in) {
    (void)qn; (void)q; (void)n;
    if (id == kAudioObjectSystemObject) { if (a->mSelector == kAudioHardwarePropertyDefaultOutputDevice) memcpy(&usual, in, 4); return 0; }
    Fake *f = find(id);
    if (!f || f->dead) return '!obj';
    if (a->mSelector == kAudioDevicePropertyHogMode) {
        // Whatever it is set to, it turns around. The system's own output goes elsewhere.
        if (f->owner == -1) { f->owner = getpid(); if (usual == f->id) usual = 7; }
        else if (f->owner == getpid()) f->owner = -1;
        else return '!hog';
        return 0;
    }
    if (a->mSelector == kAudioStreamPropertyPhysicalFormat) {
        if (f->owner != -1 && f->owner != getpid()) return '!hog';
        if (!f->stuck) { memcpy(&f->to, in, sizeof f->to); f->late = 5; }
        return 0;
    }
    return 'who?';
}
OSStatus AudioObjectAddPropertyListener(AudioObjectID id, const AudioObjectPropertyAddress *a, AudioObjectPropertyListenerProc p, void *own) { (void)id; (void)a; (void)own; tells = p; listening++; return 0; }
OSStatus AudioObjectRemovePropertyListener(AudioObjectID id, const AudioObjectPropertyAddress *a, AudioObjectPropertyListenerProc p, void *own) { (void)id; (void)a; (void)p; (void)own; if (!--listening) tells = NULL; return 0; }
OSStatus AudioDeviceCreateIOProcID(AudioObjectID id, AudioDeviceIOProc p, void *own, AudioDeviceIOProcID *out) { (void)own; find(id)->proc = p; *out = p; return 0; }
OSStatus AudioDeviceDestroyIOProcID(AudioObjectID id, AudioDeviceIOProcID p) { (void)p; find(id)->proc = NULL; return 0; }
static void *run(void *own) {
    Fake *f = own;
    static uint8_t b[512 * 8];
    // It may be stopped at any moment, and this is the one that is running until it has come back.
    for (AudioDeviceIOProc now; (now = __atomic_load_n(&f->runs, __ATOMIC_ACQUIRE));) {
        Form v = virtual_of(f);
        AudioBufferList l = { 1, {{ 2, 512 * v.mBytesPerFrame, b }} };
        memset(b, 0, sizeof b);
        if (!f->dead) now(f->id, NULL, NULL, NULL, &l, NULL, NULL);
        uint32_t wide = v.mBytesPerFrame / 2, least = 32 - f->is.mBitsPerChannel;
        for (int i = 0; i < 1024 && !f->dead; i++) {
            uint32_t s = 0;
            float x;
            if (v.mFormatFlags & kAudioFormatFlagIsFloat) {
                // As the system makes whole numbers of floats: to the DAC's bits.
                memcpy(&x, b + i * 4, 4);
                s = (uint32_t)(int32_t)lrint((double)x * (1u << (f->is.mBitsPerChannel - 1))) << least;
            } else {
                for (uint32_t k = 0; k < wide; k++) s |= (uint32_t)b[(uint32_t)i * wide + k] << (32 - wide * 8 + k * 8);
                // What lies low has only its sign above it.
                if (wide * 8 > v.mBitsPerChannel && !(v.mFormatFlags & UPPER)) {
                    uint32_t up = wide * 8 - v.mBitsPerChannel;
                    if ((int32_t)(s << up) >> up != (int32_t)s) bad++;
                    s <<= up;
                }
            }
            hear((int32_t)s);
        }
        ma_sleep(1);
    }
    return NULL;
}
OSStatus AudioDeviceStart(AudioObjectID id, AudioDeviceIOProcID p) { Fake *f = find(id); if (f->no_start) return 'nope'; f->runs = p; return pthread_create(&io, NULL, run, f); }
OSStatus AudioDeviceStop(AudioObjectID id, AudioDeviceIOProcID p) { (void)p; Fake *f = find(id); if (f->runs) { __atomic_store_n(&f->runs, NULL, __ATOMIC_RELEASE); pthread_join(io, NULL); } return 0; }

static uint32_t plays(const Song *s) {
    bc_audio_play(false);
    bc_audio_exact_set(false);
    bc_audio_exact_set(true);
    heard.n = 0;
    put(false, s);
    bc_audio_play(true);
    return why();
}
static Form old;
static Fake *fresh(void) {
    bc_audio_play(false);
    bc_audio_exact_set(false);
    old = form(48000, 24, 4, WHOLE);
    fakes[0] = (Fake){ .id = 7, .name = "Speakers", .way = 'bltn', .owner = -1, .is = form(48000, 32, 4, WHOLE | PACKED) };
    can(&fakes[0], 32, 4, WHOLE | PACKED);
    fakes[1] = (Fake){ .id = 8, .name = "Test DAC", .way = 'usb ', .owner = -1, .is = old };
    usual = 7;
    return &fakes[1];
}
// Nothing of it is left.
static bool back(void) { return hal_same(&fakes[1].is, &old) && fakes[1].owner == -1 && !notes[0].is && !notes[1].is && !listening && !fakes[1].proc && !hal.open; }
static void quit_check(void) { _exit(back() ? 0 : 1); }

int main(void) {
    bc_audio_open(false);
    bc_audio_exact_way(hal_way());
    Song cd = song("cd.wav", 44100, 16, 0.5), deep = song("deep.wav", 96000, 24, 0.5), whole = song("whole.wav", 48000, 32, 0.3), lasts = song("lasts.wav", 44100, 16, 120), high = song("high.wav", 192000, 16, 0.1);
    Fake *f;

    puts("whole numbers, all the way");
    // As a real DAC lists them: every format twice.
    f = fresh();
    can(f, 24, 4, WHOLE); can(f, 16, 2, WHOLE | PACKED); can(f, 24, 4, WHOLE | ALONE); can(f, 16, 2, WHOLE | PACKED | ALONE);
    SEE(plays(&cd) == WHY_PLAYS && facts[2] == 16 && f->owner == getpid() && f->is.mFormatFlags & ALONE && f->is.mSampleRate == 44100 && notes[0].is);
    wait_ms(1500);
    SEE(heard_song(&cd, cd.frames * 2, true));
    SEE(plays(&deep) == WHY_PLAYS && facts[2] == 24 && hal.laid.down == 8 && f->is.mSampleRate == 96000);
    wait_ms(1500);
    SEE(heard_song(&deep, deep.frames * 2, true));
    bc_audio_exact_set(false);
    SEE(back());
    SEE(plays(&whole) == WHY_UNFIT && back());
    SEE(plays(&high) == WHY_UNFIT && back());
    f = fresh();
    can(f, 24, 4, WHOLE | UPPER | ALONE);
    SEE(plays(&deep) == WHY_PLAYS && facts[2] == 24 && hal.laid.wide == 4 && !hal.laid.down);
    wait_ms(1500);
    SEE(heard_song(&deep, deep.frames * 2, true));
    f = fresh();
    can(f, 24, 3, WHOLE | PACKED | ALONE); can(f, 32, 4, WHOLE | PACKED | ALONE);
    SEE(plays(&deep) == WHY_PLAYS && facts[2] == 24 && hal.laid.wide == 3);
    wait_ms(1500);
    SEE(heard_song(&deep, deep.frames * 2, true));
    SEE(plays(&whole) == WHY_PLAYS && facts[2] == 32);
    wait_ms(1200);
    SEE(heard_song(&whole, whole.frames * 2, true));

    puts("floats on the way");
    f = fresh();
    can(f, 24, 3, WHOLE | PACKED); can(f, 32, 4, WHOLE | PACKED);
    SEE(plays(&deep) == WHY_PLAYS && facts[2] == 24 && hal.laid.real);
    wait_ms(1500);
    SEE(heard_song(&deep, deep.frames * 2, true));
    SEE(plays(&cd) == WHY_PLAYS);
    wait_ms(1500);
    SEE(heard_song(&cd, cd.frames * 2, true));
    SEE(plays(&whole) == WHY_UNFIT && back());

    puts("errors");
    f = fresh();
    can(f, 16, 2, WHOLE | PACKED | ALONE);
    f->owner = 1;
    SEE(plays(&cd) == WHY_COMING && hal_same(&f->is, &old) && f->owner == 1);
    f->owner = -1;
    wait_ms(700);
    SEE(why() == WHY_PLAYS || g.ended);
    SEE(heard_song(&cd, cd.frames * 2, true));
    f = fresh();
    can(f, 16, 2, WHOLE | PACKED | ALONE);
    f->stuck = true;
    SEE(plays(&cd) == WHY_FAILED && back() && g.playing);
    f = fresh();
    can(f, 16, 2, WHOLE | PACKED | ALONE);
    f->no_start = true;
    SEE(plays(&cd) == WHY_FAILED && back());

    puts("the system's own output");
    f = fresh();
    can(f, 16, 2, WHOLE | PACKED | ALONE);
    usual = 8;
    SEE(plays(&lasts) == WHY_PLAYS && usual == 7);
    bc_audio_play(false);
    wait_ms(3300);
    SEE(back() && usual == 8);   // paused for a while: all of it is given back
    bc_audio_play(true);
    SEE(why() == WHY_PLAYS && usual == 7);
    fakes[0].id = 9;             // the user picks another meanwhile
    usual = 9;
    bc_audio_exact_set(false);
    SEE(back() && usual == 9);

    puts("taken away");
    f = fresh();
    can(f, 16, 2, WHOLE | PACKED | ALONE);
    SEE(plays(&lasts) == WHY_PLAYS);
    f->owner = 1;
    if (tells) tells(8, 0, NULL, NULL);
    wait_ms(100);
    SEE(why() == WHY_FAILED && g.playing && f->owner == 1);
    f = fresh();
    can(f, 16, 2, WHOLE | PACKED | ALONE);
    SEE(plays(&lasts) == WHY_PLAYS);
    f->dead = true;
    if (tells) tells(8, 0, NULL, NULL);
    wait_ms(100);
    SEE(why() == WHY_NO_DAC && !g.playing && !hal.open && !listening);

    puts("quitting, and crashing");
    f = fresh();
    can(f, 16, 2, WHOLE | PACKED | ALONE);
    notes[0].is = notes[1].is = NULL;
    fflush(stdout);
    pid_t child = fork();
    if (!child) {
        // What is asked for last is done first.
        atexit(quit_check);
        atexit(hal_close);
        if (plays(&lasts) != WHY_PLAYS) _exit(2);
        exit(0);
    }
    int how = -1;
    waitpid(child, &how, 0);
    if (how) printf("      ended by signal %d, or with %d\n", WIFSIGNALED(how) ? WTERMSIG(how) : 0, WEXITSTATUS(how));
    SEE(WIFEXITED(how) && WEXITSTATUS(how) == 0);
    SEE(plays(&lasts) == WHY_PLAYS && notes[0].is);
    AudioDeviceStop(8, NULL);    // gone in the middle of it: only the note is left, and the DAC as it was
    memset(&hal, 0, sizeof hal);
    exact.open = false;
    f->owner = -1;
    listening = 0;
    f->proc = NULL;
    SEE(!hal_same(&f->is, &old));
    hal_repair();
    SEE(back());

    SEE(kept == 0);
    printf(bad ? "%d BAD\n" : "all good\n", bad);
    return bad != 0;
}
