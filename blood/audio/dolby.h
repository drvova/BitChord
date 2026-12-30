// Dolby Digital and Digital Plus, as stereo: see dolby.c.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct Dolby Dolby;
enum { DOLBY_MOST = 1536 };  // frames a packet holds at most
Dolby *dolby_open(void);
void dolby_reset(Dolby *d, bool fresh);
void dolby_close(Dolby *d);
// Decodes a packet into up to DOLBY_MOST stereo frames, and says how many and at what rate.
uint32_t dolby_decode(Dolby *d, const uint8_t *b, size_t len, float *out, uint32_t *rate);
