// The phone's motor: Android's through java/, and on iOS in `ios/buzz.m`. A computer has none.
#include <stdint.h>
#if defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__)
typedef int bc_audio_buzz_is_in_buzz_m;
#elif defined(__ANDROID__)
extern void bitchord_buzz(uint32_t how);
void bc_audio_buzz(uint32_t how) { bitchord_buzz(how); }
#else
void bc_audio_buzz(uint32_t how) { (void)how; }
#endif
