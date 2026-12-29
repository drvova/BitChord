// The Mac's hog mode for `exact.h`: the DAC is this app's alone, and works in whole numbers at the song's rate. The
// samples go to it as those where it has a format no other app can mix into. Where it has none, the system wants
// floats, which hold 24 bits exactly, and makes whole numbers of them again; a song with more goes the usual way then.
//
// The DAC keeps the format it was given when an app is done, so the old one is put back: on closing, on quitting, and,
// when the app crashed, by a note, the next time it starts.
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>

typedef struct { AudioStreamBasicDescription format; UInt32 stream; } Before;  // the stream as its place in the list
static struct {
    AudioObjectID device, stream;
    atomic_bool open;
    bool moved;                     // the DAC was the system's own output
    AudioObjectID instead;          // what the system took in its place
    Before before;
    AudioStreamBasicDescription as; // what the DAC works in now
    Laid laid;
    AudioDeviceIOProcID proc;
} hal;

static bool hal_get(AudioObjectID of, AudioObjectPropertySelector what, AudioObjectPropertyScope scope, void *out, UInt32 size) {
    AudioObjectPropertyAddress a = { what, scope, 0 };
    UInt32 n = size;
    return !AudioObjectGetPropertyData(of, &a, 0, NULL, &n, out) && n == size;
}
static bool hal_set(AudioObjectID of, AudioObjectPropertySelector what, const void *to, UInt32 size) {
    AudioObjectPropertyAddress a = { what, kAudioObjectPropertyScopeGlobal, 0 };
    return !AudioObjectSetPropertyData(of, &a, 0, NULL, size, to);
}
// All of a list, to be freed, and how many. NULL for none.
static void *hal_list(AudioObjectID of, AudioObjectPropertySelector what, AudioObjectPropertyScope scope, size_t each, UInt32 *n) {
    AudioObjectPropertyAddress a = { what, scope, 0 };
    UInt32 size = 0;
    *n = 0;
    if (AudioObjectGetPropertyDataSize(of, &a, 0, NULL, &size) || !size) return NULL;
    void *all = calloc(1, size);
    if (!all) return NULL;
    if (AudioObjectGetPropertyData(of, &a, 0, NULL, &size, all) || !(*n = (UInt32)(size / each))) { free(all); return NULL; }
    return all;
}
static uint32_t hal_text(AudioObjectID of, AudioObjectPropertySelector what, char *out, size_t cap) {
    CFStringRef s = NULL;
    *out = 0;
    if (!hal_get(of, what, kAudioObjectPropertyScopeGlobal, &s, sizeof s) || !s) return 0;
    if (!CFStringGetCString(s, out, (CFIndex)cap, kCFStringEncodingUTF8)) *out = 0;
    CFRelease(s);
    return (uint32_t)strlen(out);
}
static bool hal_alive(AudioObjectID d) {
    UInt32 is = 0;
    return d && hal_get(d, kAudioDevicePropertyDeviceIsAlive, kAudioObjectPropertyScopeGlobal, &is, sizeof is) && is;
}
static AudioObjectID hal_main(void) {
    AudioObjectID d = 0;
    hal_get(kAudioObjectSystemObject, kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, &d, sizeof d);
    return d;
}

// Whether it is a DAC to use: one on USB, or the one whose name has in it what BITCHORD_DAC says.
static uint32_t hal_takes(AudioObjectID d, char *name, size_t cap) {
    const char *own = getenv("BITCHORD_DAC");
    UInt32 way = 0, n = 0;
    if (!hal_alive(d)) return 0;
    if (!(own && *own) && (!hal_get(d, kAudioDevicePropertyTransportType, kAudioObjectPropertyScopeGlobal, &way, sizeof way) || way != kAudioDeviceTransportTypeUSB)) return 0;
    free(hal_list(d, kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput, sizeof(AudioObjectID), &n));
    if (!n) return 0;
    if (!hal_text(d, kAudioObjectPropertyName, name, cap)) snprintf(name, cap, "USB DAC");
    if (own && *own && !strstr(name, own)) return 0;
    return (uint32_t)strlen(name);
}
// The system's own output when that is a DAC, or the first there is. While one is open it stays with that: with the DAC
// taken, the system goes to another output by itself.
static uint32_t hal_find(char *name, size_t cap) {
    if (hal.open) return hal_alive(hal.device) ? hal_takes(hal.device, name, cap) : 0;
    AudioObjectID d = hal_main();
    uint32_t len = hal_takes(d, name, cap);
    UInt32 n;
    AudioObjectID *all = len ? NULL : hal_list(kAudioObjectSystemObject, kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, sizeof *all, &n);
    for (UInt32 i = 0; all && i < n && !len; i++) len = hal_takes(d = all[i], name, cap);
    free(all);
    hal.device = len ? d : 0;
    return len;
}

// Whose the DAC is: -1 for everybody's.
static pid_t hal_owner(AudioObjectID d) {
    pid_t who = -1;
    hal_get(d, kAudioDevicePropertyHogMode, kAudioObjectPropertyScopeGlobal, &who, sizeof who);
    return who;
}
// Setting this turns it around, whatever is set, so it is only set when that is what is wanted.
static bool hal_hog(AudioObjectID d, bool on) {
    pid_t to = on ? getpid() : -1;
    if ((hal_owner(d) == getpid()) != on) hal_set(d, kAudioDevicePropertyHogMode, &to, sizeof to);
    return (hal_owner(d) == getpid()) == on;
}

static bool hal_same(const AudioStreamBasicDescription *a, const AudioStreamBasicDescription *b) {
    const AudioFormatFlags tell = kAudioFormatFlagIsFloat | kAudioFormatFlagIsBigEndian | kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsNonMixable;
    return a->mSampleRate == b->mSampleRate && a->mFormatID == b->mFormatID && !((a->mFormatFlags ^ b->mFormatFlags) & tell) && a->mBitsPerChannel == b->mBitsPerChannel && a->mBytesPerFrame == b->mBytesPerFrame && a->mChannelsPerFrame == b->mChannelsPerFrame;
}
// The stream gets there some time after it was told to.
static bool hal_shape(AudioObjectID stream, const AudioStreamBasicDescription *to) {
    AudioStreamBasicDescription is;
    for (int i = 0; i <= 100; i++) {
        if (hal_get(stream, kAudioStreamPropertyPhysicalFormat, kAudioObjectPropertyScopeGlobal, &is, sizeof is) && hal_same(&is, to)) return true;
        if (!i && !hal_set(stream, kAudioStreamPropertyPhysicalFormat, to, sizeof *to)) return false;
        usleep(10000);
    }
    return false;
}

// How samples lie in a format, or no bits for one that isn't of use here.
static Laid hal_lies(const AudioStreamBasicDescription *f) {
    Laid no = {0}, l = no;
    uint32_t bits = f->mBitsPerChannel, wide = f->mBytesPerFrame / 2;
    if (f->mFormatID != kAudioFormatLinearPCM || f->mChannelsPerFrame != 2 || f->mFormatFlags & (kAudioFormatFlagIsBigEndian | kAudioFormatFlagIsNonInterleaved)) return no;
    if (f->mFormatFlags & kAudioFormatFlagIsFloat) { l = (Laid){24, 4, 0, 1}; return bits == 32 && wide == 4 ? l : no; }
    if (!(f->mFormatFlags & kAudioFormatFlagIsSignedInteger) || (bits != 16 && bits != 24 && bits != 32) || wide < bits / 8 || wide > 4) return no;
    l = (Laid){bits, wide, f->mFormatFlags & kAudioFormatFlagIsAlignedHigh ? 0 : wide * 8 - bits, 0};
    return l;
}

// The best of a DAC's formats for a song: just its rate, whole numbers, and the least that has room for its bits; for 0,
// a song without bits of its own, 24 do. Of two with the same bits, the one nobody can mix into. -1 for none.
static int hal_pick(const AudioStreamRangedDescription *all, UInt32 n, uint32_t rate, uint32_t bits) {
    int best = -1;
    uint32_t least = 0;
    for (UInt32 i = 0; i < n; i++) {
        const AudioStreamBasicDescription *f = &all[i].mFormat;
        Laid l = hal_lies(f);
        // A range of rates has none of its own.
        bool at = f->mSampleRate == rate || (!f->mSampleRate && all[i].mSampleRateRange.mMinimum <= rate && rate <= all[i].mSampleRateRange.mMaximum);
        if (!at || !l.bits || l.real || l.bits < bits) continue;
        uint32_t rank = (!bits && l.bits == 16 ? 64 : l.bits) * 2 + !(f->mFormatFlags & kAudioFormatFlagIsNonMixable);
        if (best < 0 || rank < least) { best = (int)i; least = rank; }
    }
    return best;
}

#define HAL_NOTE CFSTR("dac before")
#define HAL_WHOSE CFSTR("dac")
// What to put back should this app not get to it, or with NULL that there is nothing.
static void hal_note(AudioObjectID d, const Before *b) {
    CFStringRef id = NULL;
    CFDataRef data = NULL;
    if (b && hal_get(d, kAudioDevicePropertyDeviceUID, kAudioObjectPropertyScopeGlobal, &id, sizeof id) && id) data = CFDataCreate(NULL, (const UInt8 *)b, sizeof *b);
    CFPreferencesSetAppValue(HAL_WHOSE, data ? id : NULL, kCFPreferencesCurrentApplication);
    CFPreferencesSetAppValue(HAL_NOTE, data, kCFPreferencesCurrentApplication);
    CFPreferencesAppSynchronize(kCFPreferencesCurrentApplication);
    if (data) CFRelease(data);
    if (id) CFRelease(id);
}
// Does what such a note says, if the DAC is there and nobody has it now.
static void hal_repair(void) {
    CFTypeRef id = CFPreferencesCopyAppValue(HAL_WHOSE, kCFPreferencesCurrentApplication), data = CFPreferencesCopyAppValue(HAL_NOTE, kCFPreferencesCurrentApplication);
    Before b;
    if (id && data && CFGetTypeID(id) == CFStringGetTypeID() && CFGetTypeID(data) == CFDataGetTypeID() && CFDataGetLength(data) == sizeof b) {
        CFDataGetBytes(data, CFRangeMake(0, sizeof b), (UInt8 *)&b);
        UInt32 n = 0, k = 0;
        AudioObjectID *all = hal_list(kAudioObjectSystemObject, kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, sizeof *all, &n);
        for (UInt32 i = 0; all && i < n; i++) {
            CFStringRef is = NULL;
            if (!hal_get(all[i], kAudioDevicePropertyDeviceUID, kAudioObjectPropertyScopeGlobal, &is, sizeof is) || !is) continue;
            if (CFEqual(is, id) && hal_owner(all[i]) == -1) {
                AudioObjectID *streams = hal_list(all[i], kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput, sizeof *streams, &k);
                if (streams && b.stream < k) hal_shape(streams[b.stream], &b.format);
                free(streams);
                hal_note(0, NULL);
            }
            CFRelease(is);
        }
        free(all);
    }
    if (id) CFRelease(id);
    if (data) CFRelease(data);
}

// The DAC's own thread.
static OSStatus hal_wants(AudioObjectID d, const AudioTimeStamp *now, const AudioBufferList *in, const AudioTimeStamp *in_at, AudioBufferList *out, const AudioTimeStamp *out_at, void *own) {
    (void)d; (void)now; (void)in; (void)in_at; (void)out_at; (void)own;
    if (hal.before.stream >= out->mNumberBuffers) return 0;
    AudioBuffer *b = &out->mBuffers[hal.before.stream];
    if (b->mData) exact_lay(b->mData, b->mDataByteSize / (hal.laid.wide * 2), hal.laid);
    return 0;
}
// It was pulled out, taken away, or made to work in another way.
static OSStatus hal_news(AudioObjectID of, UInt32 n, const AudioObjectPropertyAddress *what, void *own) {
    (void)of; (void)n; (void)what; (void)own;
    AudioStreamBasicDescription is;
    if (!hal.open) return 0;
    if (!hal_alive(hal.device) || hal_owner(hal.device) != getpid() || !hal_get(hal.stream, kAudioStreamPropertyPhysicalFormat, kAudioObjectPropertyScopeGlobal, &is, sizeof is) || !hal_same(&is, &hal.as)) bc_audio_exact_lost();
    return 0;
}
static void hal_listen(bool on) {
    const struct { AudioObjectID of; AudioObjectPropertySelector what; } all[] = { {hal.device, kAudioDevicePropertyDeviceIsAlive}, {hal.device, kAudioDevicePropertyHogMode}, {hal.stream, kAudioStreamPropertyPhysicalFormat} };
    for (int i = 0; i < 3; i++) {
        AudioObjectPropertyAddress a = { all[i].what, kAudioObjectPropertyScopeGlobal, 0 };
        if (on) AudioObjectAddPropertyListener(all[i].of, &a, hal_news, NULL);
        else AudioObjectRemovePropertyListener(all[i].of, &a, hal_news, NULL);
    }
}

// Everything back as it was, in the other order.
static void hal_back(void) {
    if (hal_alive(hal.device)) {
        // A note stays for a DAC that didn't take it back.
        if (hal_owner(hal.device) != getpid() || hal_shape(hal.stream, &hal.before.format)) hal_note(0, NULL);
        hal_hog(hal.device, false);
        // The system went to another output by itself, but doesn't always come back. What the user chose since stays.
        if (hal.moved && hal_main() == hal.instead) hal_set(kAudioObjectSystemObject, kAudioHardwarePropertyDefaultOutputDevice, &hal.device, sizeof hal.device);
    }
    hal.moved = false;
}
static void hal_close(void) {
    if (!hal.open) return;
    hal.open = false;
    hal_listen(false);
    AudioDeviceStop(hal.device, hal.proc);
    AudioDeviceDestroyIOProcID(hal.device, hal.proc);
    hal_back();
}

static int hal_open(uint32_t rate, uint32_t bits, uint32_t *has, uint32_t *late) {
    static bool quits;
    AudioObjectID d = hal.device;
    pid_t who = hal_owner(d);
    UInt32 n = 0, k = 0;
    if (!hal_alive(d)) return DAC_FAILED;
    if (who != -1 && who != getpid()) return DAC_BUSY;
    // Nothing is touched before it is clear that the DAC takes the song.
    AudioObjectID *streams = hal_list(d, kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput, sizeof *streams, &n);
    AudioStreamRangedDescription *all = NULL;
    int at = -1;
    for (UInt32 i = 0; i < n && at < 0; i++) {
        free(all);
        all = hal_list(streams[i], kAudioStreamPropertyAvailablePhysicalFormats, kAudioObjectPropertyScopeGlobal, sizeof *all, &k);
        at = all ? hal_pick(all, k, rate, bits) : -1;
        hal.stream = streams[i];
        hal.before.stream = i;
    }
    free(streams);
    int result = at < 0 ? DAC_UNFIT : DAC_FAILED;
    if (at < 0 || !hal_get(hal.stream, kAudioStreamPropertyPhysicalFormat, kAudioObjectPropertyScopeGlobal, &hal.before.format, sizeof hal.before.format)) { free(all); return result; }
    AudioObjectID main = hal_main();
    if (!hal_hog(d, true)) {
        free(all);
        // Somebody was quicker.
        return hal_owner(d) != -1 ? DAC_BUSY : DAC_FAILED;
    }
    hal_note(d, &hal.before);
    if (!quits) { atexit(hal_close); quits = true; }
    bool good = false;
    for (int i = 0; i < 4 && at >= 0 && !good; i++) {
        AudioStreamBasicDescription is;
        Float64 runs = 0;
        hal.as = all[at].mFormat;
        hal.as.mSampleRate = rate;
        Laid to = hal_lies(&hal.as);
        all[at].mFormat.mFormatID = 0;
        bool there = hal_shape(hal.stream, &hal.as);
        // The rest of it follows a little later.
        for (int w = 0; there && w <= 100; w++) {
            if (w) usleep(10000);
            if (hal_get(hal.stream, kAudioStreamPropertyVirtualFormat, kAudioObjectPropertyScopeGlobal, &is, sizeof is) && is.mSampleRate == rate
                && hal_get(d, kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal, &runs, sizeof runs) && runs == rate) break;
            if (w == 100) there = false;
        }
        if (there) {
            // What it wants of us, which needn't be what the DAC gets. Neither may have less than the song.
            hal.laid = hal_lies(&is);
            if (to.bits < hal.laid.bits) hal.laid.bits = to.bits;
            good = hal.laid.bits && hal.laid.bits >= bits;
            if (!good) result = DAC_UNFIT;
        }
        if (!good) at = hal_pick(all, k, rate, bits);
    }
    free(all);
    if (good) {
        good = !AudioDeviceCreateIOProcID(d, hal_wants, NULL, &hal.proc);
        hal.open = good;
        if (good) hal_listen(true);
        if (good && AudioDeviceStart(d, hal.proc)) {
            hal.open = false;
            hal_listen(false);
            AudioDeviceDestroyIOProcID(d, hal.proc);
            good = false;
        }
        if (!good) result = DAC_FAILED;
    }
    // By now the system has gone elsewhere, if it did.
    hal.instead = hal_main();
    hal.moved = main == d && hal.instead != d;
    if (!good) { hal_back(); return result; }
    UInt32 more[4] = {0};
    hal_get(d, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput, &more[0], sizeof *more);
    hal_get(d, kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput, &more[1], sizeof *more);
    hal_get(d, kAudioDevicePropertyBufferFrameSize, kAudioObjectPropertyScopeGlobal, &more[2], sizeof *more);
    hal_get(hal.stream, kAudioStreamPropertyLatency, kAudioObjectPropertyScopeGlobal, &more[3], sizeof *more);
    *has = hal.laid.bits;
    *late = more[0] + more[1] + more[2] * 2 + more[3];
    return DAC_OPEN;
}
static const Dac hal_dac = { hal_find, hal_open, hal_close };

static const Dac *hal_way(void) {
    static bool looked;
    if (!looked) {
        looked = true;
        // The system's news comes on a thread of its own: the window's waits for some of it.
        // It is kAudioHardwarePropertyRunLoop, which Apple keeps among its older names.
        CFRunLoopRef none = NULL;
        hal_set(kAudioObjectSystemObject, 'rnlp', &none, sizeof none);
        hal_repair();
    }
    return &hal_dac;
}
