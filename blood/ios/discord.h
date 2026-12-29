// The song in Discord, through its Social SDK, in builds that were given it: see ios/build.sh.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

// In discord.cpp, all for the main thread. `news` lets the SDK do its work and says what `Phone.discord` is to know, and `hear` takes
// what that answered. `now` is in seconds since 1970.
uint32_t bitchord_discord_news(int64_t now);
void bitchord_discord_hear(const char *said, int64_t now);

// In system.m: what of the linked account is kept in the keychain. NULL forgets it. How long it is, or 0.
void bitchord_discord_keep(const char *text);
size_t bitchord_discord_kept(char *out, size_t len);

#ifdef __cplusplus
}
#endif
