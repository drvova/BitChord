// Dolby Digital and Digital Plus (AC-3, E-AC-3), folded down to stereo. The decoder is FFmpeg 6.1.1's, in vendor/ac3, under the LGPL 2.1
// or later. A Dolby Atmos mix on a streaming service is Digital Plus: what is heard is the 5.1 it carries for players that can't place
// sounds overhead, which this is one of.
#include "dolby.h"
#if defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__) && !defined(__OBJC__)
// On iOS it is compiled with the host: see ios/dolby.m.
typedef int bc_dolby_is_in_the_host;
#else
// Before the names of this file are hidden, which is not for theirs.
#include <errno.h>
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#pragma GCC visibility push(hidden)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#include "vendor/ac3/around.h"
#include "vendor/ac3/ac3defs.h"
#include "vendor/ac3/ac3.h"
#include "vendor/ac3/ac3tab.h"
#include "vendor/ac3/ac3dec_data.h"
#include "vendor/ac3/eac3_data.h"
#include "vendor/ac3/ac3_parser_internal.h"
#include "vendor/ac3/ac3dec.h"
#include "vendor/ac3/ac3.c"
#include "vendor/ac3/ac3tab.c"
#include "vendor/ac3/ac3dec_data.c"
#include "vendor/ac3/eac3_data.c"
#include "vendor/ac3/ac3_parser.c"
#include "vendor/ac3/ac3dsp.c"
#include "vendor/ac3/eac3dec.c"
#include "vendor/ac3/ac3dec.c"
#pragma GCC diagnostic pop

struct Dolby { AC3DecodeContext s; };

// Written once, by whoever comes first: others wait that moment. Without pthread_once, which Windows doesn't have.
static atomic_int tables;
static void write_tables(void) {
    int none = 0;
    if (atomic_compare_exchange_strong(&tables, &none, 1)) { ac3_tables_init(); atomic_store(&tables, 2); }
    while (atomic_load(&tables) != 2) {}
}

Dolby *dolby_open(void) {
    Dolby *d = malloc(sizeof *d);
    if (!d) return NULL;
    write_tables();
    dolby_reset(d, true);
    return d;
}

void dolby_reset(Dolby *d, bool fresh) {
    if (!fresh) free(d->s.downmix_coeffs[0]);
    memset(d, 0, sizeof *d);
    AC3DecodeContext *s = &d->s;
    turn_init(&s->turn_128, 128);
    turn_init(&s->turn_256, 256);
    window_init(s->window, 5.0, 256);
    memcpy(s->dith_state.state, FIRST_NOISE, sizeof FIRST_NOISE);
    s->drc_scale = 1;
    s->downmixed = 1;
    for (int i = 0; i < AC3_MAX_CHANNELS; i++) { s->xcfptr[i] = s->transform_coeffs[i]; s->dlyptr[i] = s->delay[i]; }
}

void dolby_close(Dolby *d) {
    if (!d) return;
    free(d->s.downmix_coeffs[0]);
    free(d);
}

// One frame of the main mix, whose header has been read: `ac3_decode_frame` without what only FFmpeg needs.
static uint32_t one_frame(AC3DecodeContext *s, float *out) {
    if (!s->channels) return 0;
    s->out_channels = s->channels > 2 ? 2 : s->channels;
    s->output_mode = s->channels > 2 ? AC3_CHMODE_STEREO : s->channel_mode;
    // Mono and a bass channel: the bass is left out, as in every other fold.
    if (s->channels == 2 && s->lfe_on) { s->out_channels = 1; s->output_mode = AC3_CHMODE_MONO | AC3_OUTPUT_LFEON; }
    else if (s->channels != s->out_channels && set_downmix_coeffs(s) < 0) return 0;
    const uint8_t *map = ff_ac3_dec_channel_map[s->output_mode & ~AC3_OUTPUT_LFEON][0];
    for (int ch = 0; ch < AC3_MAX_CHANNELS; ch++) s->outptr[ch] = s->output[ch];
    for (int ch = 0; ch < s->out_channels; ch++) s->outptr[map[ch]] = s->output_buffer[ch];
    for (int b = 0; b < s->num_blocks; b++) {
        // A damaged one ends the frame. What is left of it is silence.
        if (decode_audio_block(s, b, 0)) {
            for (int ch = 0; ch < s->out_channels; ch++) memset(s->output_buffer[ch] + b * AC3_BLOCK_SIZE, 0, sizeof(float) * (size_t)(s->num_blocks - b) * AC3_BLOCK_SIZE);
            memset(s->delay, 0, sizeof s->delay);
            break;
        }
        for (int ch = 0; ch < s->out_channels; ch++) s->outptr[map[ch]] += AC3_BLOCK_SIZE;
    }
    uint32_t n = (uint32_t)s->num_blocks * AC3_BLOCK_SIZE;
    const float *l = s->output_buffer[0], *r = s->output_buffer[s->out_channels > 1 ? 1 : 0];
    for (uint32_t i = 0; i < n; i++) { out[2 * i] = l[i]; out[2 * i + 1] = r[i]; }
    return n;
}

uint32_t dolby_decode(Dolby *d, const uint8_t *b, size_t len, float *out, uint32_t *rate) {
    AC3DecodeContext *s = &d->s;
    uint32_t done = 0;
    while (len >= 8) {
        AC3HeaderInfo h;
        GetBitContext g;
        init_get_bits8(&g, b, (int)FFMIN(len, 64));
        if (ff_ac3_parse_header(&g, &h) || h.frame_size < 8 || h.frame_size > len) break;
        // Only the main mix. A second one, and channels to put behind it for a cinema, follow in frames of their own.
        if (h.frame_type != EAC3_FRAME_TYPE_DEPENDENT && h.substreamid == 0) {
            uint32_t frames = (uint32_t)h.num_blocks * AC3_BLOCK_SIZE;
            if (done + frames > DOLBY_MOST) break;
            init_get_bits8(&s->gbc, b, h.frame_size);
            if (!parse_frame_header(s) && s->num_blocks == h.num_blocks) {
                *rate = (uint32_t)s->sample_rate;
                done += one_frame(s, out + done * 2);
            }
        }
        b += h.frame_size;
        len -= h.frame_size;
    }
    return done;
}
#pragma GCC visibility pop
#endif
