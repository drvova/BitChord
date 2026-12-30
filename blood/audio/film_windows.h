// The films' decoder on Windows: Media Foundation, the system's own, whose H.264 pictures come as they are. Editions without
// it (the "N" ones, and servers) have no such libraries: so they are looked for, and without them the covers stand still.
#define COBJMACROS
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfobjects.h>
#include <mfreadwrite.h>
#include <stdio.h>

static struct {
    HRESULT (WINAPI *begin)(ULONG, DWORD), (WINAPI *type)(IMFMediaType **), (WINAPI *bytes)(IStream *, IMFByteStream **), (WINAPI *reader)(IMFByteStream *, IMFAttributes *, IMFSourceReader **);
} mf;
// In `mfuuid.lib`, or in the header, depending on whose they are.
static const GUID attributes_id = {0x2cd2d921, 0xc447, 0x44a7, {0xa1, 0x3c, 0x4a, 0xda, 0xbf, 0xc2, 0x47, 0xe3}};

static BOOL CALLBACK mf_find(PINIT_ONCE once, void *arg, void **out) {
    (void)once; (void)arg; (void)out;
    // From the system's folder alone.
    HMODULE plat = LoadLibraryExW(L"mfplat.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32), read = LoadLibraryExW(L"mfreadwrite.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!plat || !read) return TRUE;
    *(FARPROC *)&mf.type = GetProcAddress(plat, "MFCreateMediaType");
    *(FARPROC *)&mf.bytes = GetProcAddress(plat, "MFCreateMFByteStreamOnStream");
    *(FARPROC *)&mf.reader = GetProcAddress(read, "MFCreateSourceReaderFromByteStream");
    if (mf.type && mf.bytes && mf.reader) *(FARPROC *)&mf.begin = GetProcAddress(plat, "MFStartup");
    // It is never shut down: the next film needs it again.
    if (mf.begin && FAILED(mf.begin(MF_VERSION, MFSTARTUP_LITE))) mf.begin = NULL;
    return TRUE;
}
static bool film_can(void) {
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    InitOnceExecuteOnce(&once, mf_find, NULL, NULL);
    return mf.begin != NULL;
}

// The whole file, so that it isn't open while it plays, and can be deleted.
static IStream *film_read(const char *path, bool *pieces) {
    wchar_t wide[CLIP_PATH];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, CLIP_PATH)) return NULL;
    HANDLE f = CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER n = {0};
    IStream *s = NULL;
    HGLOBAL room = GetFileSizeEx(f, &n) && n.QuadPart > 0 && n.QuadPart <= 64 << 20 ? GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)n.QuadPart) : NULL;
    uint8_t *b = room ? GlobalLock(room) : NULL;
    DWORD did = 0;
    bool ok = b && ReadFile(f, b, (DWORD)n.QuadPart, &did, NULL) && did == (DWORD)n.QuadPart;
    // A broadcast's begin with that byte, each 188 long.
    *pieces = ok && b[0] == 0x47;
    if (b) GlobalUnlock(room);
    CloseHandle(f);
    if (!ok || FAILED(CreateStreamOnHGlobal(room, TRUE, &s))) { if (room) GlobalFree(room); return NULL; }
    ULARGE_INTEGER size = {.QuadPart = (ULONGLONG)n.QuadPart};
    s->lpVtbl->SetSize(s, size);
    return s;
}

// How its pictures lie in memory, and which part is to be seen.
typedef struct { uint32_t wide, high, row, left, top, width, height; bool sd, full; } FilmShape;
static bool film_shape(IMFSourceReader *r, FilmShape *s) {
    IMFMediaType *t = NULL;
    if (FAILED(IMFSourceReader_GetCurrentMediaType(r, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &t))) return false;
    UINT64 size = 0;
    UINT32 n = 0;
    bool ok = SUCCEEDED(IMFMediaType_GetUINT64(t, &MF_MT_FRAME_SIZE, &size));
    *s = (FilmShape){.wide = (uint32_t)(size >> 32), .high = (uint32_t)size};
    s->row = SUCCEEDED(IMFMediaType_GetUINT32(t, &MF_MT_DEFAULT_STRIDE, &n)) && (int32_t)n > 0 ? n : s->wide;
    s->width = s->wide;
    s->height = s->high;
    MFVideoArea seen;
    // 1080 lines are 1088 for the decoder, and this says so.
    if (SUCCEEDED(IMFMediaType_GetBlob(t, &MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8 *)&seen, sizeof seen, NULL)) && seen.OffsetX.value >= 0 && seen.OffsetY.value >= 0 && seen.Area.cx > 0 && seen.Area.cy > 0 &&
        (uint32_t)seen.OffsetX.value + (uint32_t)seen.Area.cx <= s->wide && (uint32_t)seen.OffsetY.value + (uint32_t)seen.Area.cy <= s->high) {
        s->left = (uint32_t)seen.OffsetX.value;
        s->top = (uint32_t)seen.OffsetY.value;
        s->width = (uint32_t)seen.Area.cx;
        s->height = (uint32_t)seen.Area.cy;
    }
    s->sd = SUCCEEDED(IMFMediaType_GetUINT32(t, &MF_MT_YUV_MATRIX, &n)) && n == MFVideoTransferMatrix_BT601;
    s->full = SUCCEEDED(IMFMediaType_GetUINT32(t, &MF_MT_VIDEO_NOMINAL_RANGE, &n)) && n == MFNominalRange_0_255;
    IMFMediaType_Release(t);
    return ok && s->wide >= 16 && s->high >= 16 && s->wide <= 8192 && s->high <= 8192 && s->row >= s->wide && s->row <= 16384;
}

static bool film_draw(uint32_t which, IMFSample *sample, const FilmShape *s, uint8_t *back, uint32_t *wide, uint32_t *high) {
    IMFMediaBuffer *b = NULL;
    if (FAILED(IMFSample_ConvertToContiguousBuffer(sample, &b))) return false;
    BYTE *at = NULL;
    DWORD len = 0;
    bool good = false;
    if (SUCCEEDED(IMFMediaBuffer_Lock(b, &at, NULL, &len))) {
        // Light, and then the two colours by turns in half as many rows. The buffer may have more rows than the picture.
        size_t rows = s->high + (s->high & 1);
        if (len >= (size_t)s->row * rows / 2 * 3) {
            rows = len / 3 * 2 / s->row / 2 * 2;
            FilmYuv in = {.y = at, .u = at + s->row * rows, .v = at + s->row * rows + 1, .y_row = s->row, .y_step = 1, .uv_row = s->row, .uv_step = 2,
                          .left = s->left, .top = s->top, .width = s->width, .height = s->height, .sd = s->sd, .full = s->full};
            good = film_fit(which, &in, back, wide, high);
        }
        IMFMediaBuffer_Unlock(b);
    }
    IMFMediaBuffer_Release(b);
    return good;
}

static IMFSourceReader *film_open(const char *path) {
    bool pieces;
    IStream *file = film_read(path, &pieces);
    if (!file) return NULL;
    IMFByteStream *bytes = NULL;
    IMFAttributes *about = NULL;
    IMFSourceReader *r = NULL;
    IMFMediaType *want = NULL;
    if (SUCCEEDED(mf.bytes(file, &bytes))) {
        if (SUCCEEDED(IMFByteStream_QueryInterface(bytes, &attributes_id, (void **)&about))) {
            IMFAttributes_SetString(about, &MF_BYTESTREAM_CONTENT_TYPE, pieces ? L"video/vnd.dlna.mpeg-tts" : L"video/mp4");
            IMFAttributes_Release(about);
        }
        if (FAILED(mf.reader(bytes, NULL, &r))) r = NULL;
        IMFByteStream_Release(bytes);
    }
    file->lpVtbl->Release(file);
    if (!r) return NULL;
    IMFSourceReader_SetStreamSelection(r, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    bool ok = SUCCEEDED(IMFSourceReader_SetStreamSelection(r, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE)) && SUCCEEDED(mf.type(&want))
        && SUCCEEDED(IMFMediaType_SetGUID(want, &MF_MT_MAJOR_TYPE, &MFMediaType_Video)) && SUCCEEDED(IMFMediaType_SetGUID(want, &MF_MT_SUBTYPE, &MFVideoFormat_NV12))
        && SUCCEEDED(IMFSourceReader_SetCurrentMediaType(r, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, want));
    if (want) IMFMediaType_Release(want);
    if (ok) return r;
    IMFSourceReader_Release(r);
    return NULL;
}

// Reads a piece once, and a film over and over. False when there was nothing to read. A piece of a music video begins at `from` in the song; for a film that is -1.
static bool film_round(uint32_t which, const char *path, uint8_t **back, int64_t *due, int64_t from) {
    IMFSourceReader *r = film_open(path);
    FilmShape shape;
    if (!r) return false;
    bool some = false, known = film_shape(r, &shape);
    // In 10,000ths of a millisecond.
    int64_t first = -1, last = -1, apart = 10000000 / 24;
    int want;
    while (*back && (want = film_wanted(which)) >= 0) {
        if (!want) { film_sleep(30); *due = film_now(); continue; }
        DWORD said = 0;
        LONGLONG at = 0;
        IMFSample *sample = NULL;
        if (FAILED(IMFSourceReader_ReadSample(r, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, NULL, &said, &at, &sample))) break;
        if (said & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) known = film_shape(r, &shape);
        // More than 30 a second are left out.
        if (sample && known && (last < 0 || at - last > 10000000 / 31)) {
            if (last >= 0) apart = at - last < 1000000 ? at - last : 1000000;
            last = at;
            if (first < 0) first = at;
            uint32_t wide, high;
            bool good = film_draw(which, sample, &shape, *back, &wide, &high);
            if (from >= 0) {
                // Drawn first, as that takes a moment too, and shown when the song gets there.
                if (good && clip_when(which, from + (at - first) / 10000) > 0) film_show(which, back, wide, high, film_now() + apart / 10000);
            } else {
                int64_t now = film_now();
                // One that took too long moves all that follow.
                if (now - *due > 100) *due = now;
                film_sleep(*due - now);
                *due += (apart + 5000) / 10000;
                if (good) film_show(which, back, wide, high, *due);
            }
            some = some || good;
        }
        if (sample) IMFSample_Release(sample);
        if (said & MF_SOURCE_READERF_ERROR) break;
        if (said & MF_SOURCE_READERF_ENDOFSTREAM) {
            // A film begins again where it is, without the moment that opening it takes.
            PROPVARIANT begin = {.vt = VT_I8};
            if (from >= 0 || first < 0 || FAILED(IMFSourceReader_SetCurrentPosition(r, &(const GUID){0}, &begin))) break;
            first = last = -1;
        }
    }
    IMFSourceReader_Release(r);
    return some || film_wanted(which) < 0;
}

typedef struct { uint32_t id; char path[]; } Roll;
static void *film_thread(void *p) {
    Roll *me = p;
    HRESULT com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    uint8_t *back = malloc((size_t)FILM_SIDE * FILM_SIDE * 4);
    int64_t due = film_now();
    while (back && film_wanted(me->id) >= 0) {
        if (me->path[0]) {
            if (!film_round(me->id, me->path, &back, &due, -1)) break;
            continue;
        }
        char path[CLIP_PATH];
        int64_t from;
        int got = clip_next(me->id, path, &from);
        if (got < 0) break;
        // One that can't be read is passed over.
        if (got > 0) film_round(me->id, path, &back, &due, from); else film_sleep(20);
    }
    film_lose(me->id);
    free(back);
    free(me);
    if (SUCCEEDED(com)) CoUninitialize();
    return NULL;
}
static bool film_start(uint32_t id, const char *path) {
    size_t n = strlen(path) + 1;
    Roll *me = film_can() ? malloc(sizeof *me + n) : NULL;
    if (!me) return false;
    me->id = id;
    memcpy(me->path, path, n);
    if (sys_thread(film_thread, me, 0)) return true;
    free(me);
    return false;
}
