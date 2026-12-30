// The dialog of a desktop for choosing a playlist file. Phones have their own in android/java and ios/main.m.
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if !(defined(__ANDROID__) || (defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE))
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>

// On the request's own thread. The path in UTF-8, "-" when nothing was chosen, and nothing when there is no dialog.
int64_t bc_net_chosen(uint8_t *out, size_t cap) {
    wchar_t path[4096] = L"";
    OPENFILENAMEW ask = {.lStructSize = sizeof ask, .lpstrFile = path, .nMaxFile = 4096, .Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY,
        .lpstrFilter = L"CSV, M3U, XSPF, JSPF, XML\0*.csv;*.tsv;*.txt;*.m3u;*.m3u8;*.xspf;*.jspf;*.json;*.xml\0"};
    if (!GetOpenFileNameW(&ask)) { if (CommDlgExtendedError() || cap < 1) return 0; out[0] = '-'; return 1; }
    int n = WideCharToMultiByte(CP_UTF8, 0, path, (int)wcslen(path), (char *)out, cap > 16384 ? 16384 : (int)cap, NULL, NULL);
    return n > 0 ? n : 0;
}
#else
#include <sys/wait.h>
#ifdef __APPLE__
static const char *const ask = "osascript -e 'POSIX path of (choose file)' 2>/dev/null";
#else
// Whichever the desktop has. 3 when it has neither.
static const char *const ask = "if command -v zenity >/dev/null 2>&1; then exec zenity --file-selection 2>/dev/null; "
    "elif command -v kdialog >/dev/null 2>&1; then exec kdialog --getopenfilename \"$HOME\" 2>/dev/null; else exit 3; fi";
#endif
int64_t bc_net_chosen(uint8_t *out, size_t cap) {
    FILE *said = cap > 1 ? popen(ask, "r") : NULL;
    if (!said) return 0;
    size_t n = fread(out, 1, cap, said);
    int how = pclose(said);
    if (WIFEXITED(how) && WEXITSTATUS(how) == 0 && n > 1) { if (out[n - 1] == '\n') n--; return (int64_t)n; }
    // 1 is what each says when the listener closes it.
    if (!WIFEXITED(how) || WEXITSTATUS(how) != 1) return 0;
    out[0] = '-';
    return 1;
}
#endif
#endif
