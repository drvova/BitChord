// `exact_windows.h` with devices that aren't there: which format it picks, what it makes of each error, and that the
// right samples arrive. Without a word it runs these; with a name and files it plays them on a real one of that name.
// Runs on Windows or in Wine: see run.sh.
#ifdef POLLED
// Wine's drivers know exclusive mode, but not together with events. So here a thread makes the events, for
// each quarter of a buffer that is free.
#define COBJMACROS
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#undef IAudioClient_Initialize
#undef IAudioClient_SetEventHandle
#undef IAudioClient_Stop
#undef IAudioClient_GetBufferSize
static HANDLE polled, poller;
static volatile bool polls;
static UINT32 quarter;
static DWORD WINAPI poll(void *c) { for (UINT32 n; polls; Sleep(1)) if (SUCCEEDED(((IAudioClient *)c)->lpVtbl->GetCurrentPadding(c, &n)) && n <= quarter * 3) SetEvent(polled); return 0; }
static HRESULT polled_event(IAudioClient *c, HANDLE h) { polled = h; polls = true; poller = CreateThread(NULL, 0, poll, c, 0, NULL); return S_OK; }
static HRESULT polled_stop(IAudioClient *c) { polls = false; WaitForSingleObject(poller, INFINITE); CloseHandle(poller); return c->lpVtbl->Stop(c); }
static HRESULT polled_size(IAudioClient *c, UINT32 *n) { HRESULT r = c->lpVtbl->GetBufferSize(c, n); quarter = *n /= 4; return r; }
#define IAudioClient_GetBufferSize polled_size
#define IAudioClient_Initialize(c, mode, flags, all, each, f, who) (c)->lpVtbl->Initialize(c, mode, 0, (all) * 4, each, f, who)
#define IAudioClient_SetEventHandle polled_event
#define IAudioClient_Stop polled_stop
#endif
#include "../player.c"
#include "songs.h"

typedef struct {
    const wchar_t *id, *name, *way;   // `way` is what it hangs on, NULL for one that doesn't tell
    DWORD state;
    uint32_t rate_most;
    int takes;                        // bits: 1 for 16, 2 for 24 in three bytes, 4 for 24 in four, 8 for 32; 16 for the short way only
    HRESULT asked, held;              // errors of IsFormatSupported and Initialize
    uint32_t block, most_ms;          // frames a buffer has to be a multiple of; the longest one
    bool pulled, dumb;                // it was unplugged; and says nothing of it by itself
} Fake;
static Fake fakes[4];
static int n_fakes, main_fake, refs;
static struct { Fake *of; WAVEFORMATEXTENSIBLE f; uint32_t frames, needs; bool failed, held, on; HANDLE event; BYTE *piece; } con;
static int opened, clients;

static ULONG STDMETHODCALLTYPE up(void *t) { (void)t; return (ULONG)++refs; }
static ULONG STDMETHODCALLTYPE down(void *t) { (void)t; return (ULONG)--refs; }
static HRESULT STDMETHODCALLTYPE nope(void) { return E_NOTIMPL; }
#define NOPE ((void *)(uintptr_t)nope)

typedef struct { void *vt; Fake *of; } Thing;
static Thing things[64];
static void *thing(void *vt, Fake *of) { static int at; Thing *t = &things[at++ % 64]; t->vt = vt; t->of = of; refs++; return t; }
#define OF(t) (((Thing *)(t))->of)

static HRESULT STDMETHODCALLTYPE r_get(IAudioRenderClient *t, UINT32 n, BYTE **out) {
    (void)t;
    if (con.of->pulled) return AUDCLNT_E_DEVICE_INVALIDATED;
    if (n != con.frames) return AUDCLNT_E_BUFFER_SIZE_ERROR;
    memset(con.piece, 0xaa, con.frames * 8);
    *out = con.piece;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE r_release(IAudioRenderClient *t, UINT32 n, DWORD flags) {
    (void)t;
    uint32_t wide = con.f.Format.wBitsPerSample / 8;
    if (heard.n < 40000000) for (uint32_t i = 0; i < n * 2; i++) {
        uint32_t v = 0;
        for (uint32_t b = 0; b < wide; b++) v |= (uint32_t)con.piece[i * wide + b] << (32 - wide * 8 + b * 8);
        hear(flags & AUDCLNT_BUFFERFLAGS_SILENT ? 0 : (int32_t)v);
    }
    ma_sleep(1);
    if (con.on && !(con.of->pulled && con.of->dumb)) SetEvent(con.event);
    return S_OK;
}
static IAudioRenderClientVtbl r_vt = { NOPE, (void *)up, (void *)down, r_get, r_release };

static int way_of(const WAVEFORMATEX *f) {
    const WAVEFORMATEXTENSIBLE *x = (const void *)f;
    if (f->nChannels != 2 || f->nBlockAlign != f->wBitsPerSample / 4 || f->nAvgBytesPerSec != f->nSamplesPerSec * f->nBlockAlign) return 0;
    if (f->wFormatTag == WAVE_FORMAT_PCM && !f->cbSize) return f->wBitsPerSample == 16 ? 1 : f->wBitsPerSample == 24 ? 2 : 8;
    if (f->wFormatTag != WAVE_FORMAT_EXTENSIBLE || f->cbSize != 22 || memcmp(&x->SubFormat, &WAS_PCM, 16) || x->dwChannelMask != 3) return 0;
    if (f->wBitsPerSample == 16) return 1;
    return f->wBitsPerSample == 24 ? 2 : x->Samples.wValidBitsPerSample == 24 ? 4 : 8;
}
static HRESULT STDMETHODCALLTYPE c_asks(IAudioClient *t, AUDCLNT_SHAREMODE m, const WAVEFORMATEX *f, WAVEFORMATEX **near_one) {
    Fake *d = OF(t);
    if (m != AUDCLNT_SHAREMODE_EXCLUSIVE || near_one) return E_POINTER;
    if (d->asked) return d->asked;
    if (d->takes & 16 && f->wFormatTag != WAVE_FORMAT_PCM) return AUDCLNT_E_UNSUPPORTED_FORMAT;
    return way_of(f) & d->takes && f->nSamplesPerSec <= d->rate_most ? S_OK : AUDCLNT_E_UNSUPPORTED_FORMAT;
}
static HRESULT STDMETHODCALLTYPE c_init(IAudioClient *t, AUDCLNT_SHAREMODE m, DWORD flags, REFERENCE_TIME all, REFERENCE_TIME each, const WAVEFORMATEX *f, const GUID *who) {
    Fake *d = OF(t);
    (void)who;
    // Each client has one try.
    if (con.failed || con.held) { printf("      a client is used again\n"); bad++; return AUDCLNT_E_ALREADY_INITIALIZED; }
    con.failed = true;
    if (m != AUDCLNT_SHAREMODE_EXCLUSIVE || flags != AUDCLNT_STREAMFLAGS_EVENTCALLBACK || all != each) return E_INVALIDARG;
    HRESULT r = c_asks(t, m, f, NULL);
    if (r) return r;
    if (d->held) return d->held;
    if (d->most_ms && all > d->most_ms * 10000) return AUDCLNT_E_BUFFER_SIZE_ERROR;
    uint32_t n = (uint32_t)((double)all * f->nSamplesPerSec / 1e7 + 0.5);
    con.needs = n;
    if (d->block && n % d->block) { con.needs = (n / d->block + 1) * d->block; return AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED; }
    con.of = d;
    con.f = (WAVEFORMATEXTENSIBLE){0};
    memcpy(&con.f, f, sizeof *f + f->cbSize);
    con.frames = n;
    con.held = true;
    free(con.piece);
    con.piece = malloc(n * 8);
    opened++;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE c_size(IAudioClient *t, UINT32 *n) { (void)t; *n = con.needs; return S_OK; }
static HRESULT STDMETHODCALLTYPE c_after(IAudioClient *t, REFERENCE_TIME *n) { (void)t; *n = 100000; return S_OK; }
static HRESULT STDMETHODCALLTYPE c_padding(IAudioClient *t, UINT32 *n) { *n = 0; return OF(t)->pulled ? AUDCLNT_E_DEVICE_INVALIDATED : S_OK; }
static HRESULT STDMETHODCALLTYPE c_period(IAudioClient *t, REFERENCE_TIME *usual, REFERENCE_TIME *least) { (void)t; *usual = 100000; *least = 30000; return S_OK; }
static HRESULT STDMETHODCALLTYPE c_start(IAudioClient *t) { (void)t; con.on = true; SetEvent(con.event); return S_OK; }
static HRESULT STDMETHODCALLTYPE c_stop(IAudioClient *t) { (void)t; con.on = false; return S_OK; }
static HRESULT STDMETHODCALLTYPE c_event(IAudioClient *t, HANDLE h) { (void)t; con.event = h; return S_OK; }
static HRESULT STDMETHODCALLTYPE c_service(IAudioClient *t, REFIID id, void **out) { if (memcmp(id, &WAS_IRENDER, 16)) return E_NOINTERFACE; *out = thing(&r_vt, OF(t)); return S_OK; }
static ULONG STDMETHODCALLTYPE c_down(IAudioClient *t) { con.failed = con.held = false; return down(t); }
static IAudioClientVtbl c_vt = { NOPE, (void *)up, c_down, c_init, c_size, c_after, c_padding, c_asks, NOPE, c_period, c_start, c_stop, NOPE, c_event, c_service };

static HRESULT STDMETHODCALLTYPE k_to(IConnector *t, LPWSTR *out) { *out = CoTaskMemAlloc(wcslen(OF(t)->way) * 2 + 2); wcscpy(*out, OF(t)->way); return S_OK; }
static IConnectorVtbl k_vt = { NOPE, (void *)up, (void *)down, NOPE, NOPE, NOPE, NOPE, NOPE, NOPE, NOPE, k_to };
static HRESULT STDMETHODCALLTYPE t_get(IDeviceTopology *t, UINT i, IConnector **out) { if (i) return E_INVALIDARG; *out = thing(&k_vt, OF(t)); return S_OK; }
static IDeviceTopologyVtbl t_vt = { NOPE, (void *)up, (void *)down, NOPE, t_get };

static HRESULT STDMETHODCALLTYPE s_get(IPropertyStore *t, REFPROPERTYKEY k, PROPVARIANT *v) {
    if (memcmp(k, &WAS_NAME, sizeof *k)) return E_FAIL;
    v->vt = VT_LPWSTR;
    v->pwszVal = CoTaskMemAlloc(wcslen(OF(t)->name) * 2 + 2);
    wcscpy(v->pwszVal, OF(t)->name);
    return S_OK;
}
static IPropertyStoreVtbl s_vt = { NOPE, (void *)up, (void *)down, NOPE, NOPE, s_get };

static HRESULT STDMETHODCALLTYPE d_turn(IMMDevice *t, REFIID id, DWORD c, PROPVARIANT *p, void **out) {
    (void)c; (void)p;
    if (!memcmp(id, &WAS_ITOPOLOGY, 16)) { if (!OF(t)->way) return E_NOINTERFACE; *out = thing(&t_vt, OF(t)); return S_OK; }
    if (memcmp(id, &WAS_ICLIENT, 16)) return E_NOINTERFACE;
    if (OF(t)->pulled) return AUDCLNT_E_DEVICE_INVALIDATED;
    clients++;
    *out = thing(&c_vt, OF(t));
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE d_store(IMMDevice *t, DWORD how, IPropertyStore **out) { (void)how; *out = thing(&s_vt, OF(t)); return S_OK; }
static HRESULT STDMETHODCALLTYPE d_id(IMMDevice *t, LPWSTR *out) { *out = CoTaskMemAlloc(wcslen(OF(t)->id) * 2 + 2); wcscpy(*out, OF(t)->id); return S_OK; }
static HRESULT STDMETHODCALLTYPE d_state(IMMDevice *t, DWORD *out) { *out = OF(t)->state; return S_OK; }
static IMMDeviceVtbl d_vt = { NOPE, (void *)up, (void *)down, d_turn, d_store, d_id, d_state };

static HRESULT STDMETHODCALLTYPE l_count(IMMDeviceCollection *t, UINT *n) { (void)t; *n = 0; for (int i = 0; i < n_fakes; i++) *n += fakes[i].state == DEVICE_STATE_ACTIVE; return S_OK; }
static HRESULT STDMETHODCALLTYPE l_item(IMMDeviceCollection *t, UINT k, IMMDevice **out) {
    (void)t;
    for (int i = 0; i < n_fakes; i++) if (fakes[i].state == DEVICE_STATE_ACTIVE && !k--) { *out = thing(&d_vt, &fakes[i]); return S_OK; }
    return E_INVALIDARG;
}
static IMMDeviceCollectionVtbl l_vt = { NOPE, (void *)up, (void *)down, l_count, l_item };
static HRESULT STDMETHODCALLTYPE e_list(IMMDeviceEnumerator *t, EDataFlow w, DWORD s, IMMDeviceCollection **out) { (void)t; if (w != eRender || s != DEVICE_STATE_ACTIVE) return E_INVALIDARG; *out = thing(&l_vt, NULL); return S_OK; }
static HRESULT STDMETHODCALLTYPE e_main(IMMDeviceEnumerator *t, EDataFlow w, ERole r, IMMDevice **out) { (void)t; (void)w; (void)r; if (main_fake < 0) return E_FAIL; *out = thing(&d_vt, &fakes[main_fake]); return S_OK; }
static HRESULT STDMETHODCALLTYPE e_one(IMMDeviceEnumerator *t, LPCWSTR id, IMMDevice **out) {
    (void)t;
    for (int i = 0; i < n_fakes; i++) if (!wcscmp(fakes[i].id, id)) { *out = thing(&d_vt, &fakes[i]); return S_OK; }
    return E_FAIL;
}
static IMMDeviceEnumeratorVtbl e_vt = { NOPE, (void *)up, (void *)down, e_list, e_main, e_one };
static HRESULT fake_devices(IMMDeviceEnumerator **out) { *out = thing(&e_vt, NULL); return S_OK; }

// Has this DAC alone play the song from its start.
static uint32_t plays(const Song *s) {
    bc_audio_play(false);
    bc_audio_exact_set(false);
    bc_audio_exact_set(true);
    heard.n = 0;
    put(false, s);
    bc_audio_play(true);
    return why();
}
#define DAC(...) (Fake){ .id = L"{dac}", .name = L"Test DAC", .way = L"{2}.\\\\?\\usb#vid_152a&pid_8750&mi_00#7&1#{6994ad04-93ef-11d0-a3cc-00a0c9223196}\\global/00010001", .state = DEVICE_STATE_ACTIVE, .rate_most = 768000, __VA_ARGS__ }

// Plays files on a real device through the whole of it, and leaves the comparing to others.
static int real(int n, char **files) {
    printf("found: %s\n", (bc_audio_exact_set(true), exact_look(exact_now()), dac.name));
    for (int i = 0; i < n; i++) {
        double length = bc_audio_load(false, (const uint8_t *)files[i], strlen(files[i]), 0), at, all;
        uint32_t k;
        bc_audio_play(true);
        why();
        printf("%s: %.2f s, why %u, %u Hz, %u bits", files[i], length, facts[0], facts[1], facts[2]);
        printf(", %u in %u bytes, %u frames late\n", was.laid.bits, was.laid.wide, was.late);
        fflush(stdout);
        for (int t = 0; t < 1500 && !(bc_audio_state(&at, &all, &k) & 2); t++) wait_ms(20);
        printf("  ended at %.3f s, why %u\n", at, why());
    }
    bc_audio_exact_set(false);
    return 0;
}

int main(int argc, char **argv) {
    bc_audio_open(false);
    if (argc > 1) return real(argc - 1, argv + 1);
    was_enumerate = fake_devices;
    Song cd = song("cd.wav", 44100, 16, 0.5), deep = song("deep.wav", 96000, 24, 0.5), odd = song("odd.wav", 88200, 24, 0.3), whole = song("whole.wav", 48000, 32, 0.3), next = song("next.wav", 44100, 16, 0.2);
    n_fakes = 1;

    puts("which format");
    fakes[0] = DAC(.takes = 1 | 2 | 4 | 8);
    SEE(plays(&cd) == WHY_PLAYS && facts[2] == 16 && con.f.Format.wBitsPerSample == 16 && con.f.Format.nSamplesPerSec == 44100);
    wait_ms(1500);
    SEE(heard_song(&cd, cd.frames * 2, true));
    SEE(plays(&deep) == WHY_PLAYS && facts[2] == 24 && con.f.Format.wBitsPerSample == 24 && con.f.Format.nSamplesPerSec == 96000);
    wait_ms(1500);
    SEE(heard_song(&deep, deep.frames * 2, true));
    fakes[0] = DAC(.takes = 4);
    SEE(plays(&deep) == WHY_PLAYS && facts[2] == 24 && con.f.Format.wBitsPerSample == 32 && con.f.Samples.wValidBitsPerSample == 24);
    wait_ms(1500);
    SEE(heard_song(&deep, deep.frames * 2, true));
    SEE(plays(&cd) == WHY_PLAYS && facts[2] == 24 && con.f.Samples.wValidBitsPerSample == 24);
    wait_ms(1500);
    SEE(heard_song(&cd, cd.frames * 2, true));
    fakes[0] = DAC(.takes = 1 | 8);
    SEE(plays(&deep) == WHY_PLAYS && facts[2] == 32 && con.f.Samples.wValidBitsPerSample == 32);
    wait_ms(1500);
    SEE(heard_song(&deep, deep.frames * 2, true));
    SEE(plays(&whole) == WHY_PLAYS && facts[2] == 32);
    wait_ms(1000);
    SEE(heard_song(&whole, whole.frames * 2, true));
    fakes[0] = DAC(.takes = 1 | 2 | 4);
    SEE(plays(&whole) == WHY_UNFIT && !con.on);
    fakes[0] = DAC(.takes = 1 | 16);
    SEE(plays(&cd) == WHY_PLAYS && con.f.Format.wFormatTag == WAVE_FORMAT_PCM);
    SEE(plays(&deep) == WHY_UNFIT);
    fakes[0] = DAC(.takes = 1 | 2, .rate_most = 48000);
    SEE(plays(&deep) == WHY_UNFIT && facts[1] == 96000);

    puts("the buffer's size");
    fakes[0] = DAC(.takes = 2, .block = 128);
    clients = opened = 0;
    SEE(plays(&odd) == WHY_PLAYS && con.frames == 1792 && !(con.frames % 128) && opened == 1);
    wait_ms(1000);
    SEE(heard_song(&odd, odd.frames * 2, true));
    fakes[0] = DAC(.takes = 2, .most_ms = 11);
    SEE(plays(&deep) == WHY_PLAYS && con.frames == 960);
    fakes[0] = DAC(.takes = 2, .most_ms = 12, .block = 160);
    SEE(plays(&odd) == WHY_PLAYS && con.frames == 960);

    puts("errors");
    fakes[0] = DAC(.takes = 15, .asked = AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED);
    SEE(plays(&cd) == WHY_DENIED && !con.on);
    fakes[0] = DAC(.takes = 15, .held = AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED);
    SEE(plays(&cd) == WHY_DENIED && exact.mode == USUAL && g.playing);
    fakes[0] = DAC(.takes = 15, .held = AUDCLNT_E_ENDPOINT_CREATE_FAILED);
    SEE(plays(&cd) == WHY_FAILED && g.playing);
    // It is kept out for a while, comes free, and gets the song.
    fakes[0] = DAC(.takes = 15, .held = AUDCLNT_E_DEVICE_IN_USE);
    SEE(plays(&cd) == WHY_COMING && g.playing);
    wait_ms(700);
    SEE(why() == WHY_COMING && !con.on);
    fakes[0].held = S_OK;
    wait_ms(700);
    SEE(why() == WHY_PLAYS || g.ended);
    wait_ms(1200);
    SEE(heard_song(&cd, cd.frames * 2, true));
    // Nobody lets go of it: after 10 s the song goes the usual way, and only the start of another asks again, after 30 s.
    fakes[0].held = AUDCLNT_E_DEVICE_IN_USE;
    SEE(plays(&cd) == WHY_COMING);
    wait_ms(11500);
    SEE(why() == WHY_BUSY && exact.mode == USUAL && g.playing);

    puts("two songs without a gap");
    fakes[0] = DAC(.takes = 15);
    SEE(plays(&cd) == WHY_PLAYS);
    put(true, &next);
    static float lanes[LANES * CURVE * 2];
    for (int k = 0; k < 2; k++) for (int i = 0; i < CURVE; i++) lanes[(k * LANES + GAIN) * CURVE + i] = 1;
    SEE(bc_audio_mix(0.5, 0, 0, 0, 1, 0, 0, lanes, LANES * CURVE * 2));
    wait_ms(2000);
    Song both = cd;
    both.frames = cd.frames + next.frames;
    both.bytes = malloc(both.frames * 4);
    memcpy(both.bytes, cd.bytes, cd.frames * 4);
    memcpy(both.bytes + cd.frames * 4, next.bytes, next.frames * 4);
    SEE(heard_song(&both, both.frames * 2, true));

    puts("pulled out");
    for (int dumb = 0; dumb < 2; dumb++) {
        Song lasts = song("lasts.wav", 44100, 16, 120);
        fakes[0] = DAC(.takes = 15, .dumb = dumb);
        SEE(plays(&lasts) == WHY_PLAYS);
        wait_ms(200);
        fakes[0].pulled = true;
        fakes[0].state = DEVICE_STATE_NOTPRESENT;
        for (int i = 0; i < 100 && g.playing; i++) wait_ms(20);
        SEE(!g.playing && why() == WHY_NO_DAC && facts[4] & 4 && !exact.open && !was.thread);
        // And in again: it goes on where it was, once told to.
        fakes[0].pulled = false;
        fakes[0].state = DEVICE_STATE_ACTIVE;
        wait_ms(1100);
        bc_audio_play(true);
        SEE(why() == WHY_PLAYS && g.deck[g.live].at > 0);
        bc_audio_play(false);
        wait_ms(3300);
        SEE(!exact.open && !was.thread);  // paused for a while, others can have it
        free(lasts.bytes);
    }

    puts("which device");
    Song lasts = song("lasts.wav", 44100, 16, 120);
    fakes[0] = (Fake){ .id = L"{speakers}", .name = L"Speakers", .way = L"{2}.\\\\?\\hdaudio#func_01&ven_10ec#4&1#{6994ad04-93ef-11d0-a3cc-00a0c9223196}\\elineouttopo/00010001", .state = DEVICE_STATE_ACTIVE, .rate_most = 48000, .takes = 1 };
    fakes[1] = DAC(.takes = 15, .id = L"{one}", .name = L"One");
    fakes[2] = DAC(.takes = 15, .id = L"{two}", .name = L"Zwei \u00fc");
    fakes[3] = (Fake){ .id = L"{mute}", .name = L"Mute", .state = DEVICE_STATE_ACTIVE };
    n_fakes = 4;
    SEE(plays(&lasts) == WHY_PLAYS && !strcmp(dac.name, "One"));
    // The system's own output changes: the song stays where it is, and the next one after a pause follows.
    main_fake = 2;
    wait_ms(1500);
    SEE(why() == WHY_PLAYS && !strcmp(dac.name, "One") && con.of == &fakes[1]);
    SEE(plays(&lasts) == WHY_PLAYS && !strcmp(dac.name, "Zwei \xc3\xbc") && con.of == &fakes[2]);
    n_fakes = 1;
    main_fake = 0;
    bc_audio_exact_set(false);
    SEE(plays(&lasts) == WHY_NO_DAC);
    _wputenv(L"BITCHORD_DAC=peak");
    SEE(plays(&lasts) == WHY_PLAYS && !strcmp(dac.name, "Speakers"));
    _wputenv(L"BITCHORD_DAC=");

    bc_audio_exact_set(false);
    SEE(refs == 0);  // everything was let go of
    printf(bad ? "%d BAD\n" : "all good\n", bad);
    return bad != 0;
}
