// Shared by the checks of a system's way to a DAC: songs of noise, which use every bit, and what a DAC has to get of them.
#include <stdio.h>
static int bad;
#define SEE(x) do { bool ok_ = (x); printf("%s  %s\n", ok_ ? "ok  " : "BAD ", #x); fflush(stdout); if (!ok_) bad++; } while (0)

typedef struct { const char *path; uint32_t rate, bits, frames; uint8_t *bytes; } Song;
static void put32(FILE *f, uint32_t v) { for (int i = 0; i < 4; i++) fputc((int)(v >> (i * 8) & 255), f); }
static void put16(FILE *f, uint32_t v) { for (int i = 0; i < 2; i++) fputc((int)(v >> (i * 8) & 255), f); }
static Song song(const char *path, uint32_t rate, uint32_t bits, double seconds) {
    Song s = { path, rate, bits, (uint32_t)(rate * seconds), NULL };
    uint32_t n = s.frames * 2 * bits / 8;
    static uint32_t x = 1;
    s.bytes = malloc(n);
    for (uint32_t i = 0; i < n; i++) { x = x * 1664525 + 1013904223; s.bytes[i] = (uint8_t)(x >> 24); }
    FILE *f = fopen(path, "wb");
    fputs("RIFF", f); put32(f, 36 + n); fputs("WAVEfmt ", f); put32(f, 16); put16(f, 1); put16(f, 2);
    put32(f, rate); put32(f, rate * 2 * bits / 8); put16(f, 2 * bits / 8); put16(f, bits); fputs("data", f); put32(f, n);
    fwrite(s.bytes, 1, n, f);
    fclose(f);
    return s;
}
// One of its samples, at the top of 32 bits.
static int32_t sample(const Song *s, uint32_t i) {
    uint32_t v = 0, each = s->bits / 8;
    for (uint32_t b = 0; b < each; b++) v |= (uint32_t)s->bytes[i * each + b] << (32 - s->bits + b * 8);
    return (int32_t)v;
}
static double put(bool waiting, const Song *s) { return bc_audio_load(waiting, (const uint8_t *)s->path, strlen(s->path), 0); }
static uint32_t facts[5];
static uint32_t why(void) { uint8_t name[128]; bc_audio_exact_state(facts, 5, name, sizeof name); return facts[0]; }

// What a DAC got, as samples at the top of 32 bits.
static struct { int32_t *at; uint32_t n, cap; } heard;
static void hear(int32_t v) {
    if (heard.n == heard.cap) heard.at = realloc(heard.at, (heard.cap = heard.cap ? heard.cap * 2 : 1 << 16) * sizeof *heard.at);
    heard.at[heard.n++] = v;
}
// Silence, and then the song from its start, whole or as far as it was heard: every sample of it, and at least `least`.
static bool heard_song(const Song *s, uint32_t least, bool whole) {
    uint32_t i = 0, k = 0;
    while (i < heard.n && !heard.at[i]) i++;
    while (k < s->frames * 2 && !sample(s, k)) k++;
    for (; i < heard.n && k < s->frames * 2; i++, k++) if (heard.at[i] != sample(s, k)) { printf("      differs at %u of %u\n", k, s->frames * 2); return false; }
    printf("      %u of %u samples, all the same\n", k, s->frames * 2);
    if (whole) for (; i < heard.n; i++) if (heard.at[i]) return false;
    return k >= least && (!whole || k == s->frames * 2);
}
static void wait_ms(int ms) { for (int i = 0; i < ms; i += 20) { bc_audio_exact_tend(); ma_sleep(20); } }
