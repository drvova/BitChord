// The few names of Apple's that `exact_mac.h` uses, written down by hand so that it can be checked away from a Mac.
// Not Apple's header, and no part of the app.
#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef uint32_t UInt32;
typedef uint8_t UInt8;
typedef int32_t OSStatus;
typedef double Float64;
typedef unsigned char Boolean;
typedef long CFIndex;
typedef unsigned long CFTypeID;
typedef const void *CFTypeRef;
typedef const struct Thing *CFStringRef, *CFDataRef;
typedef const struct __CFAllocator *CFAllocatorRef;
typedef struct __CFRunLoop *CFRunLoopRef;
typedef struct { CFIndex location, length; } CFRange;
static inline CFRange CFRangeMake(CFIndex a, CFIndex n) { return (CFRange){a, n}; }
enum { kCFStringEncodingUTF8 = 0x08000100 };
extern const CFStringRef kCFPreferencesCurrentApplication;
CFStringRef fake_string(const char *s);
#define CFSTR(s) fake_string(s)
void CFRelease(CFTypeRef);
Boolean CFEqual(CFTypeRef, CFTypeRef);
CFTypeID CFGetTypeID(CFTypeRef);
CFTypeID CFStringGetTypeID(void);
CFTypeID CFDataGetTypeID(void);
Boolean CFStringGetCString(CFStringRef, char *, CFIndex, uint32_t);
CFDataRef CFDataCreate(CFAllocatorRef, const UInt8 *, CFIndex);
CFIndex CFDataGetLength(CFDataRef);
void CFDataGetBytes(CFDataRef, CFRange, UInt8 *);
void CFPreferencesSetAppValue(CFStringRef, CFTypeRef, CFStringRef);
CFTypeRef CFPreferencesCopyAppValue(CFStringRef, CFStringRef);
Boolean CFPreferencesAppSynchronize(CFStringRef);
