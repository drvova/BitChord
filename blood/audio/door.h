// Opening the app on Windows, where a program with a window has nobody to tell what went wrong: it gets a log, says so
// when it can't open or breaks down, and draws without the graphics card when that did it the last time.
#if defined(_WIN32)
#define DOOR_SOFT 5  // openings without the graphics card before it gets another chance
static struct {
    wchar_t dir[MAX_PATH], log[MAX_PATH + 16];
    HANDLE mark;       // held by who is opening: its first byte is '!' until that went well, or a digit
    char then;         // what goes in the mark once the window stands, 0 for nothing
    sys_lock lock;
    LPTOP_LEVEL_EXCEPTION_FILTER before;
    bool on;
    volatile bool broke;  // the mark stays as it is, however long the message is up
} door = { .mark = INVALID_HANDLE_VALUE, .lock = SYS_LOCK_NEW };

static void door_put(char c) {
    DWORD n;
    if (door.mark == INVALID_HANDLE_VALUE) return;
    SetFilePointer(door.mark, 0, NULL, FILE_BEGIN);
    if (c) WriteFile(door.mark, &c, 1, &n, NULL);
    SetEndOfFile(door.mark);
    FlushFileBuffers(door.mark);
}
static void door_stands(void) {
    sys_lock_take(&door.lock);
    door_put(door.then);
    if (door.mark != INVALID_HANDLE_VALUE) CloseHandle(door.mark);
    door.mark = INVALID_HANDLE_VALUE;
    sys_lock_drop(&door.lock);
}
static void *door_wait(void *unused) { (void)unused; sys_sleep(4000); if (!door.broke) door_stands(); return NULL; }

static void door_say(const wchar_t *what) {
    wchar_t text[MAX_PATH + 600];
    _snwprintf(text, sizeof text / sizeof *text - 1, L"%ls\n\nWhat happened is written in\n%ls", what, door.log);
    text[sizeof text / sizeof *text - 1] = 0;
    fflush(stderr);
    MessageBoxW(NULL, text, L"BitChord", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
}
static LONG WINAPI door_broke(EXCEPTION_POINTERS *e) {
    static volatile LONG once;
    if (InterlockedExchange(&once, 1)) return door.before ? door.before(e) : EXCEPTION_CONTINUE_SEARCH;
    door.broke = true;
    HMODULE in = NULL;
    char name[MAX_PATH] = "";
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)e->ExceptionRecord->ExceptionAddress, &in);
    if (in) GetModuleFileNameA(in, name, sizeof name - 1);
    fprintf(stderr, "bitchord: broke down with 0x%08lx in %s+0x%llx\n", (unsigned long)e->ExceptionRecord->ExceptionCode, name, (unsigned long long)((char *)e->ExceptionRecord->ExceptionAddress - (char *)in));
    door_say(L"BitChord broke down and has to close. Open it again: if it was the graphics card, it goes on without.");
    return door.before ? door.before(e) : EXCEPTION_CONTINUE_SEARCH;
}

static void door_soft(void) {
    SetEnvironmentVariableW(L"BLOOD_UI_PREFER_WARP", L"1");
    door.then = '0' + DOOR_SOFT;
    fprintf(stderr, "bitchord: draws without the graphics card\n");
}
static void door_open(void) {
    if (wcsstr(GetCommandLineW(), L"--headless")) return;
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", door.dir, MAX_PATH - 32);
    if (!n || n >= MAX_PATH - 32) return;
    door.on = true;
    wcscat(door.dir, L"\\BitChord");
    CreateDirectoryW(door.dir, NULL);
    wchar_t old[MAX_PATH + 16], mark[MAX_PATH + 16];
    _snwprintf(door.log, MAX_PATH + 15, L"%ls\\log.txt", door.dir);
    _snwprintf(old, MAX_PATH + 15, L"%ls\\log-before.txt", door.dir);
    _snwprintf(mark, MAX_PATH + 15, L"%ls\\opening", door.dir);
    old[MAX_PATH + 15] = mark[MAX_PATH + 15] = 0;
    // Whoever started it from a console, or keeps what it says, goes on getting that.
    HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
    if (!err || err == INVALID_HANDLE_VALUE || GetFileType(err) == FILE_TYPE_UNKNOWN) {
        MoveFileExW(door.log, old, MOVEFILE_REPLACE_EXISTING);
        if (_wfreopen(door.log, L"w", stderr)) {
            setvbuf(stderr, NULL, _IONBF, 0);
            SetStdHandle(STD_ERROR_HANDLE, (HANDLE)_get_osfhandle(_fileno(stderr)));
        }
    }
    OSVERSIONINFOEXW v = { .dwOSVersionInfoSize = sizeof v };
    LONG (WINAPI *version)(OSVERSIONINFOEXW *) = (LONG (WINAPI *)(OSVERSIONINFOEXW *))(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    if (version) version(&v);
    fprintf(stderr, "bitchord: opens on Windows %lu.%lu.%lu\n", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber);
    DISPLAY_DEVICEW card = { .cb = sizeof card };
    for (DWORD i = 0; i < 16 && EnumDisplayDevicesW(NULL, i, &card, 0); i++)
        if (card.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) fprintf(stderr, "bitchord: draws with %ls\n", card.DeviceString);
    door.before = SetUnhandledExceptionFilter(door_broke);
    // Nobody else may have it: a second one that opens meanwhile doesn't take the first for one that broke down.
    door.mark = CreateFileW(mark, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    char was = 0;
    if (door.mark == INVALID_HANDLE_VALUE || !ReadFile(door.mark, &was, 1, &n, NULL) || !n) was = 0;
    if (was == '!') door_soft();
    else if (was > '0' && was <= '0' + DOOR_SOFT) { door_soft(); door.then = (char)(was - 1); }
    door_put(door.then ? door.then : '!');
    sys_thread(door_wait, NULL, 0);
}
// How opening goes: 0 it starts, 1 the window didn't come and is tried without the graphics card, 2 it didn't come at all,
// 3 the window is there, 4 what belongs beside the program isn't, 5 it closes as it should.
void bc_audio_door(uint32_t step) {
    if (step == 0) door_open();
    if (!door.on) return;
    if (step == 1) door_soft();
    if (step == 2) {
        HRESULT (WINAPI *make)(void *, int, const GUID *, void **) = NULL;
        static const GUID device = { 0x189819f1, 0x1db6, 0x4b57, { 0xbe, 0x54, 0x18, 0x21, 0x33, 0x9b, 0x85, 0xf7 } };
        HMODULE lib = GetModuleHandleW(L"d3d12.dll");
        if (lib) make = (HRESULT (WINAPI *)(void *, int, const GUID *, void **))(void *)GetProcAddress(lib, "D3D12CreateDevice");
        fprintf(stderr, "bitchord: no window; Direct3D 12 says 0x%08lx\n", make ? (unsigned long)make(NULL, 0xb000, &device, NULL) : 0ul);
        door_stands();
        door_say(L"BitChord couldn't open its window. It needs Windows 10 or 11 with Direct3D 12: updating Windows and the graphics driver usually helps.");
    }
    if (step == 3) fprintf(stderr, "bitchord: the window is there\n");
    if (step == 4) { fprintf(stderr, "bitchord: no fonts beside it\n"); door_say(L"Parts of BitChord are missing. Extract the whole zip first (right-click it, then Extract All), and open bitchord.exe in the folder that makes."); }
    if (step == 5) { fprintf(stderr, "bitchord: closed\n"); door_stands(); }
}
#else
void bc_audio_door(uint32_t step) { (void)step; }
#endif
