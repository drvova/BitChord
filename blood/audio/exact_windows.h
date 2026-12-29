// WASAPI's exclusive mode for `exact.h`: the DAC is this app's alone, and what goes into its buffer goes to the driver
// without the system's mixer. The DAC asks for each buffer with an event. All of it but the looking is done on a thread
// of its own, so it doesn't matter what the window's thread does with COM.
//
// Nothing has to be given back: Windows keeps the DAC's usual format for itself, also when this app crashes.
#define COBJMACROS
#include <windows.h>
#include <mmreg.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <devicetopology.h>
#include <cfgmgr32.h>
#include <avrt.h>

// Under names of their own: what the system's headers and libraries have of these differs from kit to kit.
static const GUID WAS_ENUMERATOR = {0xbcde0395, 0xe52f, 0x467c, {0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e}};
static const GUID WAS_IENUMERATOR = {0xa95664d2, 0x9614, 0x4f35, {0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6}};
static const GUID WAS_ICLIENT = {0x1cb9ad4c, 0xdbfa, 0x4c32, {0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2}};
static const GUID WAS_IRENDER = {0xf294acfc, 0x3146, 0x4483, {0xa7, 0xbf, 0xad, 0xdc, 0xa7, 0xc2, 0x60, 0xe2}};
static const GUID WAS_ITOPOLOGY = {0x2a07407e, 0x6497, 0x4a18, {0x97, 0x87, 0x32, 0xf7, 0x9b, 0xd0, 0xd9, 0x8f}};
static const GUID WAS_PCM = {0x00000001, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
// The DAC's own name, and then that with what it is: "Speakers (Topping D10)".
static const PROPERTYKEY WAS_NAME = {{0x026e516e, 0xb814, 0x414b, {0x83, 0xcd, 0x85, 0x6d, 0x6f, 0xef, 0x48, 0x22}}, 2};
static const PROPERTYKEY WAS_LONG_NAME = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};

enum { WAS_ID = 256, WAS_KNOWN = 32, WAS_PIECE_MS = 20 };
static struct {
    wchar_t id[WAS_ID];     // the DAC of the last look
    struct { uint64_t id; bool usb; } known[WAS_KNOWN];
    uint32_t n_known;
    // What is open.
    HANDLE thread, ready, quit;
    uint32_t rate, bits;    // as asked
    int result;             // one of `exact.h`'s
    Laid laid;
    uint32_t late;
} was;

static HRESULT was_devices(IMMDeviceEnumerator **out) { return CoCreateInstance(&WAS_ENUMERATOR, NULL, CLSCTX_ALL, &WAS_IENUMERATOR, (void **)out); }
// A test puts devices of its own here.
static HRESULT (*was_enumerate)(IMMDeviceEnumerator **) = was_devices;

// A device on USB, or below one there, as with the drivers some makers bring. A Bluetooth stick is on USB too, but the
// headphones behind it aren't.
static bool was_on_usb(const wchar_t *path) {
    if (!_wcsnicmp(path, L"\\\\?\\usb#", 8)) return true;
    // "\\\\?\\a#b#c#{...}" is of the device "a\\b\\c". The proper way to ask is a hole in Wine that takes the app with it; and
    // should this ever not hold, there is no such device.
    wchar_t id[MAX_DEVICE_ID_LEN];
    DEVINST node;
    size_t n = 0;
    for (const wchar_t *c = path + 4; *c && !(*c == L'#' && c[1] == L'{'); c++) {
        if (n + 1 == MAX_DEVICE_ID_LEN) return false;
        id[n++] = *c == L'#' ? L'\\' : *c;
    }
    id[n] = 0;
    if (CM_Locate_DevNodeW(&node, id, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) return false;
    for (int up = 0; up < 8 && CM_Get_Device_IDW(node, id, MAX_DEVICE_ID_LEN, 0) == CR_SUCCESS; up++) {
        if (!_wcsnicmp(id, L"BTH", 3)) return false;
        if (!_wcsnicmp(id, L"USB\\", 4)) return true;
        if (CM_Get_Parent(&node, node, 0) != CR_SUCCESS) return false;
    }
    return false;
}

static bool was_usb(IMMDevice *d, const wchar_t *id) {
    // It takes a while to find out, and never changes.
    uint64_t sum = 14695981039346656037u;
    for (const wchar_t *c = id; *c; c++) sum = (sum ^ *c) * 1099511628211u;
    for (uint32_t i = 0; i < was.n_known; i++) if (was.known[i].id == sum) return was.known[i].usb;
    IDeviceTopology *all = NULL;
    IConnector *out = NULL;
    wchar_t *to = NULL;
    bool usb = false;
    if (SUCCEEDED(IMMDevice_Activate(d, &WAS_ITOPOLOGY, CLSCTX_ALL, NULL, (void **)&all))) {
        if (SUCCEEDED(IDeviceTopology_GetConnector(all, 0, &out))) {
            // "{2}.\\?\usb#vid_152a&pid_8750&mi_00#...#{...}\global/00010001"
            if (SUCCEEDED(IConnector_GetDeviceIdConnectedTo(out, &to)) && to) {
                wchar_t *path = wcsstr(to, L"\\\\?\\"), *pin = wcsrchr(to, L'/');
                if (pin) *pin = 0;
                usb = path && was_on_usb(path);
                CoTaskMemFree(to);
            }
            IConnector_Release(out);
        }
        IDeviceTopology_Release(all);
    }
    if (was.n_known == WAS_KNOWN) was.n_known = 0;
    was.known[was.n_known].id = sum;
    was.known[was.n_known++].usb = usb;
    return usb;
}

static uint32_t was_name(IMMDevice *d, char *name, size_t cap) {
    IPropertyStore *all;
    *name = 0;
    if (FAILED(IMMDevice_OpenPropertyStore(d, STGM_READ, &all))) return 0;
    const PROPERTYKEY *keys[] = { &WAS_NAME, &WAS_LONG_NAME };
    for (int i = 0; i < 2 && !*name; i++) {
        PROPVARIANT v;
        memset(&v, 0, sizeof v);
        // One that is too long is cut, but not in the middle of a letter.
        if (SUCCEEDED(IPropertyStore_GetValue(all, keys[i], &v)) && v.vt == VT_LPWSTR && v.pwszVal)
            for (int n = (int)wcslen(v.pwszVal); n > 0; n--) {
                int len = WideCharToMultiByte(CP_UTF8, 0, v.pwszVal, n, name, (int)cap - 1, NULL, NULL);
                if (len > 0) { name[len] = 0; break; }
            }
        PropVariantClear(&v);
    }
    IPropertyStore_Release(all);
    if (!*name) snprintf(name, cap, "USB DAC");
    return (uint32_t)strlen(name);
}

// Whether it is a DAC to use: one on USB, or the one whose name has in it what BITCHORD_DAC says. Then it is noted.
static uint32_t was_takes(IMMDevice *d, char *name, size_t cap) {
    wchar_t *id = NULL;
    DWORD state = 0;
    uint32_t len = 0;
    if (FAILED(IMMDevice_GetState(d, &state)) || state != DEVICE_STATE_ACTIVE || FAILED(IMMDevice_GetId(d, &id))) return 0;
    char own[256] = "";
    const wchar_t *said = _wgetenv(L"BITCHORD_DAC");
    if (said) WideCharToMultiByte(CP_UTF8, 0, said, -1, own, sizeof own, NULL, NULL);
    if (wcslen(id) < WAS_ID && (*own || was_usb(d, id))) {
        len = was_name(d, name, cap);
        if (*own && !strstr(name, own)) len = 0;
        if (len) wcscpy(was.id, id);
    }
    CoTaskMemFree(id);
    return len;
}

// The system's own output when that is a DAC, or the first there is. While one is open it stays with that, whatever
// the system's own is by then.
static uint32_t was_find(char *name, size_t cap) {
    HRESULT com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *all = NULL;
    IMMDevice *d;
    IMMDeviceCollection *list;
    uint32_t len = 0;
    if (SUCCEEDED(was_enumerate(&all))) {
        if (was.thread) {
            DWORD state = 0;
            if (SUCCEEDED(IMMDeviceEnumerator_GetDevice(all, was.id, &d))) {
                if (SUCCEEDED(IMMDevice_GetState(d, &state)) && state == DEVICE_STATE_ACTIVE) len = was_name(d, name, cap);
                IMMDevice_Release(d);
            }
        } else {
            if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(all, eRender, eMultimedia, &d))) {
                len = was_takes(d, name, cap);
                IMMDevice_Release(d);
            }
            UINT n = 0;
            if (!len && SUCCEEDED(IMMDeviceEnumerator_EnumAudioEndpoints(all, eRender, DEVICE_STATE_ACTIVE, &list))) {
                IMMDeviceCollection_GetCount(list, &n);
                for (UINT i = 0; i < n && !len; i++) if (SUCCEEDED(IMMDeviceCollection_Item(list, i, &d))) {
                    len = was_takes(d, name, cap);
                    IMMDevice_Release(d);
                }
                IMMDeviceCollection_Release(list);
            }
        }
        IMMDeviceEnumerator_Release(all);
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return len;
}

// What `exact.h` makes of an error. 0 for one that says only that the format won't do.
static int was_refusal(HRESULT r) {
    switch (r) {
        case AUDCLNT_E_UNSUPPORTED_FORMAT: case E_INVALIDARG: return 0;
        case AUDCLNT_E_DEVICE_IN_USE: return DAC_BUSY;
        case AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED: return DAC_DENIED;
        default: return DAC_FAILED;
    }
}

// The ways to lay a sample down: 24 bits come as three bytes, or as the upper ones of four.
static const Laid was_ways[] = { {16, 2, 0, 0}, {24, 3, 0, 0}, {24, 4, 0, 0}, {32, 4, 0, 0} };
static void was_format(WAVEFORMATEXTENSIBLE *f, Laid way, uint32_t rate, bool plain) {
    memset(f, 0, sizeof *f);
    f->Format.wFormatTag = plain ? WAVE_FORMAT_PCM : WAVE_FORMAT_EXTENSIBLE;
    f->Format.nChannels = 2;
    f->Format.nSamplesPerSec = rate;
    f->Format.wBitsPerSample = (WORD)(way.wide * 8);
    f->Format.nBlockAlign = (WORD)(way.wide * 2);
    f->Format.nAvgBytesPerSec = rate * way.wide * 2;
    if (plain) return;
    f->Format.cbSize = sizeof *f - sizeof f->Format;
    f->Samples.wValidBitsPerSample = (WORD)way.bits;
    f->dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    f->SubFormat = WAS_PCM;
}

static HRESULT was_client(IMMDevice *d, IAudioClient **c) {
    *c = NULL;
    return IMMDevice_Activate(d, &WAS_ICLIENT, CLSCTX_ALL, NULL, (void **)c);
}

// Takes hold of the DAC with this format. A client that failed can't be used again, so each try has its own.
static HRESULT was_hold(IMMDevice *d, const WAVEFORMATEX *f, IAudioClient **c) {
    REFERENCE_TIME usual = 0, least = 0, piece = 0;
    HRESULT r = was_client(d, c);
    for (int i = 0; i < 5 && SUCCEEDED(r); i++) {
        if (!piece) {
            IAudioClient_GetDevicePeriod(*c, &usual, &least);
            piece = WAS_PIECE_MS * 10000 > least ? WAS_PIECE_MS * 10000 : least;
        }
        r = IAudioClient_Initialize(*c, AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, piece, piece, f, NULL);
        if (SUCCEEDED(r)) return r;
        UINT32 n = 0;
        if (r == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED && SUCCEEDED(IAudioClient_GetBufferSize(*c, &n)) && n) {
            // The driver wants whole blocks, and this is the next size that has them.
            piece = (REFERENCE_TIME)(10000.0 * 1000 / f->nSamplesPerSec * n + 0.5);
        } else if ((r == AUDCLNT_E_BUFFER_SIZE_ERROR || r == AUDCLNT_E_INVALID_DEVICE_PERIOD) && usual && piece != usual) {
            piece = usual;
        } else break;
        IAudioClient_Release(*c);
        HRESULT again = was_client(d, c);
        if (FAILED(again)) r = again;
        else r = i < 4 ? S_OK : r;
    }
    if (*c) { IAudioClient_Release(*c); *c = NULL; }
    return r;
}

// Finds the least of the DAC's ways that has room for the song's bits, at just its rate, and takes hold of it. For 0, a
// song without bits of its own, 24 do.
static int was_settle(IMMDevice *d, uint32_t rate, uint32_t bits, IAudioClient **held, Laid *laid) {
    static const uint8_t up[] = {0, 1, 2, 3}, deep[] = {1, 2, 3, 0};
    for (int i = 0; i < 4; i++) {
        Laid way = was_ways[bits ? up[i] : deep[i]];
        if (way.bits < bits) continue;
        // Some drivers know a format only in the short way to write it. 24 bits in four bytes can't be written so.
        for (int plain = 0; plain < (way.bits == way.wide * 8 ? 2 : 1); plain++) {
            WAVEFORMATEXTENSIBLE f;
            was_format(&f, way, rate, plain);
            IAudioClient *ask;
            HRESULT r = was_client(d, &ask);
            if (FAILED(r)) return was_refusal(r) ? was_refusal(r) : DAC_FAILED;
            r = IAudioClient_IsFormatSupported(ask, AUDCLNT_SHAREMODE_EXCLUSIVE, &f.Format, NULL);
            IAudioClient_Release(ask);
            // Another that is close is no use here.
            if (r == S_FALSE) continue;
            if (r == S_OK) r = was_hold(d, &f.Format, held);
            if (r == S_OK) { *laid = way; return DAC_OPEN; }
            int why = was_refusal(r);
            if (why) return why;
        }
    }
    return DAC_UNFIT;
}

static bool was_fill(IAudioRenderClient *out, UINT32 frames, bool sound) {
    BYTE *to = NULL;
    if (FAILED(IAudioRenderClient_GetBuffer(out, frames, &to))) return false;
    if (sound) exact_lay(to, frames, was.laid);
    return SUCCEEDED(IAudioRenderClient_ReleaseBuffer(out, frames, sound ? 0 : AUDCLNT_BUFFERFLAGS_SILENT));
}

static DWORD WINAPI was_thread(void *unused) {
    (void)unused;
    HRESULT com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *all = NULL;
    IMMDevice *d = NULL;
    IAudioClient *c = NULL;
    IAudioRenderClient *out = NULL;
    HANDLE wants = CreateEventW(NULL, FALSE, FALSE, NULL);
    UINT32 frames = 0;
    REFERENCE_TIME after = 0;
    int result = DAC_FAILED;
    if (wants && SUCCEEDED(was_enumerate(&all)) && SUCCEEDED(IMMDeviceEnumerator_GetDevice(all, was.id, &d))) result = was_settle(d, was.rate, was.bits, &c, &was.laid);
    // The first piece is silence, and has to be there before it starts.
    if (result == DAC_OPEN && (FAILED(IAudioClient_GetBufferSize(c, &frames)) || FAILED(IAudioClient_SetEventHandle(c, wants)) || FAILED(IAudioClient_GetService(c, &WAS_IRENDER, (void **)&out))
        || !was_fill(out, frames, false) || FAILED(IAudioClient_Start(c)))) result = DAC_FAILED;
    if (result == DAC_OPEN) {
        // One piece sounds while the next is filled.
        IAudioClient_GetStreamLatency(c, &after);
        was.late = frames * 2 + (uint32_t)((double)after * was.rate / 1e7);
    }
    was.result = result;
    SetEvent(was.ready);
    if (result == DAC_OPEN) {
        DWORD task = 0;
        HANDLE fast = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task), both[] = { was.quit, wants };
        for (int still = 0;;) {
            DWORD w = WaitForMultipleObjects(2, both, FALSE, 500);
            if (w == WAIT_OBJECT_0) break;
            // One that was pulled out may just fall silent. Asked for anything, it says so.
            UINT32 filled;
            if (w == WAIT_TIMEOUT && SUCCEEDED(IAudioClient_GetCurrentPadding(c, &filled)) && ++still < 4) continue;
            if (w == WAIT_OBJECT_0 + 1 && was_fill(out, frames, true)) { still = 0; continue; }
            bc_audio_exact_lost();
            break;
        }
        IAudioClient_Stop(c);
        if (fast) AvRevertMmThreadCharacteristics(fast);
    }
    if (out) IAudioRenderClient_Release(out);
    if (c) IAudioClient_Release(c);
    if (d) IMMDevice_Release(d);
    if (all) IMMDeviceEnumerator_Release(all);
    if (wants) CloseHandle(wants);
    if (SUCCEEDED(com)) CoUninitialize();
    return 0;
}

static void was_close(void) {
    if (was.thread) { SetEvent(was.quit); WaitForSingleObject(was.thread, INFINITE); CloseHandle(was.thread); }
    if (was.ready) CloseHandle(was.ready);
    if (was.quit) CloseHandle(was.quit);
    was.thread = was.ready = was.quit = NULL;
}
static int was_open(uint32_t rate, uint32_t bits, uint32_t *has, uint32_t *late) {
    was.rate = rate;
    was.bits = bits;
    was.result = DAC_FAILED;
    was.ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    was.quit = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (was.ready && was.quit) was.thread = CreateThread(NULL, 0, was_thread, NULL, 0, NULL);
    if (was.thread) WaitForSingleObject(was.ready, INFINITE);
    if (was.result != DAC_OPEN) { was_close(); return was.result; }
    *has = was.laid.bits;
    *late = was.late;
    return DAC_OPEN;
}
static const Dac was_dac = { was_find, was_open, was_close };
