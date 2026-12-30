// The language that the system is set to, like "de-AT" or "zh_TW.UTF-8". On Android `bridge.c` asks for it.
#if defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__) && !defined(__OBJC__)
// On iOS this is compiled with the host: see ios/net.m.
typedef int bc_net_tongue_is_in_the_host;
#else
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if defined(__ANDROID__)
extern const char *bitchord_tongue(void);
static const char *tongue(char *room, size_t len) { (void)room; (void)len; return bitchord_tongue(); }
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
static const char *tongue(char *room, size_t len) {
    room[0] = 0;
    CFArrayRef all = CFLocaleCopyPreferredLanguages();
    if (!all) return room;
    if (CFArrayGetCount(all) > 0) CFStringGetCString((CFStringRef)CFArrayGetValueAtIndex(all, 0), room, (CFIndex)len, kCFStringEncodingUTF8);
    CFRelease(all);
    return room;
}
#elif defined(_WIN32)
#include <windows.h>
static const char *tongue(char *room, size_t len) {
    wchar_t name[LOCALE_NAME_MAX_LENGTH];
    int n = GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH);
    size_t at = 0;
    for (; at + 1 < len && at < (size_t)(n > 0 ? n : 0) && name[at]; at++) room[at] = (char)name[at];
    room[at] = 0;
    return room;
}
#else
static const char *tongue(char *room, size_t len) {
    (void)room; (void)len;
    const char *names[] = { "LC_ALL", "LC_MESSAGES", "LANG" };
    for (int i = 0; i < 3; i++) { const char *x = getenv(names[i]); if (x && *x) return x; }
    return "";
}
#endif

uint64_t bc_net_tongue(uint8_t *out, size_t len) {
    char room[96];
    const char *x = tongue(room, sizeof room);
    size_t n = x ? strlen(x) : 0;
    if (n > len) return 0;
    if (n) memcpy(out, x, n);
    return n;
}
#endif
