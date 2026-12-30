// Letters into a picture, for `ink.blood`: stb_truetype over the app's own typefaces, and the system's for what they lack.
// Only ever given those files: stb_truetype trusts what it reads. One thread at a time.
#if defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__) && !defined(__OBJC__)
// On iOS this is compiled with the host: see ios/net.m.
typedef int bc_ink_is_in_the_host;
#else
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "vendor/stb_truetype.h"
#pragma GCC diagnostic pop

typedef struct {
    stbtt_fontinfo info;
    uint8_t *data;
    bool tried;
} InkFace;

static const char *const INK_CUTS[5] = {"regular", "medium", "semibold", "bold", "heavy"};
// The rest of the world's scripts, as far as the system has them. The first that knows a letter draws it.
static const char *const INK_MORE[] = {
#if defined(__ANDROID__)
    "/system/fonts/Roboto-Regular.ttf", "/system/fonts/NotoSansCJK-Regular.ttc", "/system/fonts/NotoNaskhArabic-Regular.ttf", "/system/fonts/NotoSansHebrew-Regular.ttf",
    "/system/fonts/NotoSansThai-Regular.ttf", "/system/fonts/NotoSansDevanagari-VF.ttf", "/system/fonts/NotoSansDevanagari-Regular.otf", "/system/fonts/NotoSansBengali-VF.ttf",
    "/system/fonts/NotoSansTamil-VF.ttf", "/system/fonts/NotoSansTelugu-VF.ttf", "/system/fonts/NotoSansGeorgian-VF.ttf", "/system/fonts/NotoSansArmenian-VF.ttf",
    "/system/fonts/NotoSansSymbols-Regular-Subsetted.ttf",
#elif defined(__APPLE__)
    "/System/Library/Fonts/Supplemental/Arial Unicode.ttf", "/System/Library/Fonts/PingFang.ttc", "/System/Library/Fonts/LanguageSupport/PingFang.ttc",
    "/System/Library/Fonts/Hiragino Sans GB.ttc", "/System/Library/Fonts/AppleSDGothicNeo.ttc", "/System/Library/Fonts/GeezaPro.ttc", "/System/Library/Fonts/ArialHB.ttc",
    "/System/Library/Fonts/Core/Helvetica.ttc", "/System/Library/Fonts/Core/AppleSDGothicNeo.ttc", "/System/Library/Fonts/CJK/Hiragino Sans GB.ttc",
#elif defined(_WIN32)
    "C:/Windows/Fonts/segoeui.ttf", "C:/Windows/Fonts/msyh.ttc", "C:/Windows/Fonts/YuGothM.ttc", "C:/Windows/Fonts/malgun.ttf", "C:/Windows/Fonts/msjh.ttc",
    "C:/Windows/Fonts/LeelawUI.ttf", "C:/Windows/Fonts/Nirmala.ttc", "C:/Windows/Fonts/Nirmala.ttf", "C:/Windows/Fonts/seguisym.ttf",
#else
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/google-noto-sans-cjk-vf-fonts/NotoSansCJK-VF.ttc", "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc", "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
    "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf", "/usr/share/fonts/noto/NotoSans-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSansThai-Regular.ttf",
    "/usr/share/fonts/truetype/noto/NotoSansDevanagari-Regular.ttf", "/usr/share/fonts/noto/NotoSansThai-Regular.ttf", "/usr/share/fonts/noto/NotoSansDevanagari-Regular.ttf",
    "/usr/share/fonts/truetype/freefont/FreeSans.ttf", "/usr/share/fonts/gnu-free/FreeSans.ttf",
#endif
    NULL};
enum { INK_OWN = 5, INK_FACES = INK_OWN + sizeof INK_MORE / sizeof *INK_MORE };
static InkFace ink_faces[INK_FACES];
static char ink_folder[1024];

static uint8_t *ink_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *b = NULL;
    long n = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : 0;
    if (n > 1000 && n < 200 << 20 && fseek(f, 0, SEEK_SET) == 0 && (b = malloc((size_t)n)) && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    *len = (size_t)n;
    return b;
}
#if defined(__ANDROID__)
// In android/bridge.c: a file in the app's package, for the caller to free.
extern uint8_t *bitchord_asset(const char *name, size_t *len);
#endif

static InkFace *ink_face(uint32_t i) {
    InkFace *f = &ink_faces[i];
    if (!f->tried) {
        f->tried = true;
        char path[1200];
        const char *from = ink_folder[0] ? ink_folder : getenv("BITCHORD_FONTS");
        size_t len = 0;
        if (i < INK_OWN) snprintf(path, sizeof path, "%s/sf_pro_display_%s.otf", from ? from : "fonts", INK_CUTS[i]);
        else if (INK_MORE[i - INK_OWN]) snprintf(path, sizeof path, "%s", INK_MORE[i - INK_OWN]);
        else return NULL;
#if defined(__ANDROID__)
        f->data = i < INK_OWN ? bitchord_asset(path, &len) : ink_file(path, &len);
#else
        f->data = ink_file(path, &len);
#endif
        int at = f->data ? stbtt_GetFontOffsetForIndex(f->data, 0) : -1;
        if (at < 0 || !stbtt_InitFont(&f->info, f->data, at)) { free(f->data); f->data = NULL; }
    }
    return f->data ? f : NULL;
}
void bc_ink_folder(const uint8_t *path, size_t len) {
    if (len >= sizeof ink_folder) return;
    memcpy(ink_folder, path, len);
    ink_folder[len] = 0;
    for (int i = 0; i < INK_OWN; i++) { free(ink_faces[i].data); ink_faces[i] = (InkFace){0}; }
}

// One letter from UTF-8, or 0xFFFD where it isn't that.
static uint32_t ink_next(const uint8_t *s, size_t len, size_t *at) {
    uint8_t b = s[(*at)++];
    int more = b < 0x80 ? 0 : b >> 5 == 6 ? 1 : b >> 4 == 14 ? 2 : b >> 3 == 30 ? 3 : -1;
    if (more < 0 || *at + (size_t)more > len) return 0xFFFD;
    uint32_t c = more == 0 ? b : b & (0x3F >> more);
    for (int i = 0; i < more; i++) {
        if (s[*at] >> 6 != 2) return 0xFFFD;
        c = c << 6 | (s[(*at)++] & 0x3F);
    }
    return c;
}
// Joiners, marks of direction and what picks a colour: nothing to see.
static bool ink_unseen(uint32_t c) { return c < 32 || (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x2069) || (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF; }

// The face that has the letter, and its number there. The bold cuts of the system's would each be files of megabytes more.
static InkFace *ink_find(uint32_t c, uint32_t face, int *glyph) {
    for (uint32_t i = face < INK_OWN ? face : 0; i < INK_FACES; i = i < INK_OWN ? INK_OWN : i + 1) {
        InkFace *f = ink_face(i);
        if (f && (*glyph = stbtt_FindGlyphIndex(&f->info, (int)c)) != 0) return f;
    }
    return NULL;
}

typedef struct { uint8_t *px; uint32_t w, h, rgb; float alpha; } InkSheet;
static void ink_put(const InkSheet *s, const stbtt_fontinfo *info, int glyph, float scale, float x, float y) {
    int left = (int)floorf(x), w, h, dx, dy;
    uint8_t *g = stbtt_GetGlyphBitmapSubpixel(info, scale, scale, x - (float)left, 0, glyph, &w, &h, &dx, &dy);
    if (!g) return;
    int base = (int)lroundf(y);
    for (int j = 0; j < h; j++) {
        int64_t ty = (int64_t)base + dy + j;
        if (ty < 0 || ty >= s->h) continue;
        for (int i = 0; i < w; i++) {
            int64_t tx = (int64_t)left + dx + i;
            if (tx < 0 || tx >= s->w || !g[j * w + i]) continue;
            float a = (float)g[j * w + i] / 255.f * s->alpha;
            uint8_t *p = s->px + ((size_t)ty * s->w + (size_t)tx) * 4;
            for (int c = 0; c < 3; c++) p[c] = (uint8_t)lroundf((float)p[c] + ((float)(s->rgb >> (16 - 8 * c) & 255) - (float)p[c]) * a);
        }
    }
    stbtt_FreeBitmap(g, NULL);
}
static float ink_line(const InkSheet *s, const uint8_t *text, size_t len, float x, float y, float px, uint32_t face, float track) {
    if (!(px >= 1 && px <= 2000)) return 0;
    float at = x;
    InkFace *was = NULL;
    int before = 0;
    for (size_t i = 0; i < len;) {
        uint32_t c = ink_next(text, len, &i);
        if (ink_unseen(c)) continue;
        int glyph = 0;
        InkFace *f = ink_find(c, face, &glyph);
        if (!f) { was = NULL; continue; }
        float scale = stbtt_ScaleForMappingEmToPixels(&f->info, px);
        if (was == f) at += (float)stbtt_GetGlyphKernAdvance(&f->info, before, glyph) * scale;
        if (s) ink_put(s, &f->info, glyph, scale, at, y);
        int wide, bearing;
        stbtt_GetGlyphHMetrics(&f->info, glyph, &wide, &bearing);
        at += (float)wide * scale + track * px;
        was = f;
        before = glyph;
    }
    return at - x;
}
float bc_ink_width(const uint8_t *text, size_t len, float px, uint32_t face, float track) { return ink_line(NULL, text, len, 0, 0, px, face, track); }
bool bc_ink_draw(uint8_t *rgba, size_t room, uint32_t w, uint32_t h, const uint8_t *text, size_t len, float x, float y, float px, uint32_t face, float track, uint32_t rgb, float alpha) {
    if (!w || !h || (uint64_t)w * h * 4 > room || !(x > -1e6f && x < 1e6f && y > -1e6f && y < 1e6f)) return false;
    if (!ink_face(face < INK_OWN ? face : 0)) return false;
    InkSheet s = {rgba, w, h, rgb, alpha < 0 ? 0 : alpha > 1 ? 1 : alpha};
    ink_line(&s, text, len, x, y, px, face, track);
    return true;
}
// Shapes. Each pixel is covered by as much as its middle lies inside, which is smooth enough at these sizes.
static bool ink_sheet(InkSheet *s, uint8_t *rgba, size_t room, uint32_t w, uint32_t h, uint32_t rgb, float alpha) {
    *s = (InkSheet){rgba, w, h, rgb, alpha < 0 ? 0 : alpha > 1 ? 1 : alpha};
    return w && h && w <= 16384 && h <= 16384 && (uint64_t)w * h * 4 <= room && alpha > 0;
}
static float ink_clamp(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
static void ink_dot(const InkSheet *s, int x, int y, const float rgb[3], float a) {
    uint8_t *p = s->px + ((size_t)y * s->w + (size_t)x) * 4;
    for (int c = 0; c < 3; c++) p[c] = (uint8_t)lroundf((float)p[c] + (rgb[c] - (float)p[c]) * a);
}
// The part of the picture within `reach` of a point.
static void ink_within(const InkSheet *s, float cx, float cy, float reach, int at[4]) {
    at[0] = (int)ink_clamp(floorf(cx - reach), 0, (float)s->w);
    at[1] = (int)ink_clamp(floorf(cy - reach), 0, (float)s->h);
    at[2] = (int)ink_clamp(ceilf(cx + reach) + 1, 0, (float)s->w);
    at[3] = (int)ink_clamp(ceilf(cy + reach) + 1, 0, (float)s->h);
}
// How far a point is outside a box with round corners around the middle.
static float ink_edge(float x, float y, float hw, float hh, float r) {
    float dx = fabsf(x) - hw + r, dy = fabsf(y) - hh + r;
    float ox = dx > 0 ? dx : 0, oy = dy > 0 ? dy : 0;
    return sqrtf(ox * ox + oy * oy) + fminf(fmaxf(dx, dy), 0) - r;
}
// A box around (cx, cy), turned by `turn` degrees, in one colour or, with `src`, filled with that square picture of `side` pixels.
void bc_ink_box(uint8_t *rgba, size_t room, uint32_t w, uint32_t h, float cx, float cy, float bw, float bh, float radius, float turn, uint32_t rgb, float alpha, const uint8_t *src, size_t len, uint32_t side) {
    InkSheet s;
    if (!ink_sheet(&s, rgba, room, w, h, rgb, alpha) || !(bw > 0 && bh > 0 && bw < 1e5f && bh < 1e5f && fabsf(cx) < 1e5f && fabsf(cy) < 1e5f)) return;
    if (len && (!side || side > 16384 || (uint64_t)side * side * 4 > len)) return;
    float hw = bw / 2, hh = bh / 2, si = sinf(turn * 0.017453293f), co = cosf(turn * 0.017453293f);
    radius = ink_clamp(radius, 0, fminf(hw, hh));
    int at[4];
    ink_within(&s, cx, cy, sqrtf(hw * hw + hh * hh) + 1, at);
    // A picture that is drawn smaller than it is has to be averaged, or it glitters.
    int n = len ? (int)ink_clamp(ceilf((float)side / fminf(bw, bh)), 1, 6) : 1;
    for (int y = at[1]; y < at[3]; y++) for (int x = at[0]; x < at[2]; x++) {
        float px = (float)x + 0.5f - cx, py = (float)y + 0.5f - cy;
        float u = px * co + py * si, v = py * co - px * si;
        float a = ink_clamp(0.5f - ink_edge(u, v, hw, hh, radius), 0, 1) * s.alpha;
        if (a <= 0) continue;
        float ink[3] = {(float)(rgb >> 16 & 255), (float)(rgb >> 8 & 255), (float)(rgb & 255)};
        if (len) {
            ink[0] = ink[1] = ink[2] = 0;
            for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
                float tx = ink_clamp(((u + ((float)i + 0.5f) / (float)n - 0.5f) / bw + 0.5f) * (float)side - 0.5f, 0, (float)side - 1);
                float ty = ink_clamp(((v + ((float)j + 0.5f) / (float)n - 0.5f) / bh + 0.5f) * (float)side - 0.5f, 0, (float)side - 1);
                uint32_t x0 = (uint32_t)tx, y0 = (uint32_t)ty, x1 = x0 + 1 < side ? x0 + 1 : x0, y1 = y0 + 1 < side ? y0 + 1 : y0;
                float fx = tx - (float)x0, fy = ty - (float)y0;
                for (int c = 0; c < 3; c++) {
                    float top = (float)src[((size_t)y0 * side + x0) * 4 + (size_t)c] * (1 - fx) + (float)src[((size_t)y0 * side + x1) * 4 + (size_t)c] * fx;
                    float low = (float)src[((size_t)y1 * side + x0) * 4 + (size_t)c] * (1 - fx) + (float)src[((size_t)y1 * side + x1) * 4 + (size_t)c] * fx;
                    ink[c] += (top * (1 - fy) + low * fy) / (float)(n * n);
                }
            }
        }
        ink_dot(&s, x, y, ink, a);
    }
}
// A soft shadow under such a box, unturned.
void bc_ink_shadow(uint8_t *rgba, size_t room, uint32_t w, uint32_t h, float cx, float cy, float bw, float bh, float radius, float blur, float alpha) {
    InkSheet s;
    if (!ink_sheet(&s, rgba, room, w, h, 0, alpha) || !(bw > 0 && bh > 0 && bw < 1e5f && bh < 1e5f && blur > 0 && blur < 1e4f && fabsf(cx) < 1e5f && fabsf(cy) < 1e5f)) return;
    int at[4];
    ink_within(&s, cx, cy, sqrtf(bw * bw + bh * bh) / 2 + blur, at);
    for (int y = at[1]; y < at[3]; y++) for (int x = at[0]; x < at[2]; x++) {
        float d = ink_edge((float)x + 0.5f - cx, (float)y + 0.5f - cy, bw / 2, bh / 2, ink_clamp(radius, 0, fminf(bw, bh) / 2));
        float a = ink_clamp(0.5f - d / (2 * blur), 0, 1);
        a = a * a * (3 - 2 * a) * s.alpha;
        if (a > 0) ink_dot(&s, x, y, (float[3]){0, 0, 0}, a);
    }
}
// A line with round ends.
void bc_ink_stroke(uint8_t *rgba, size_t room, uint32_t w, uint32_t h, float x1, float y1, float x2, float y2, float width, uint32_t rgb, float alpha) {
    InkSheet s;
    if (!ink_sheet(&s, rgba, room, w, h, rgb, alpha) || !(width > 0 && width < 1e4f && fabsf(x1) < 1e5f && fabsf(y1) < 1e5f && fabsf(x2) < 1e5f && fabsf(y2) < 1e5f)) return;
    const float ink[3] = {(float)(rgb >> 16 & 255), (float)(rgb >> 8 & 255), (float)(rgb & 255)};
    float dx = x2 - x1, dy = y2 - y1, len = dx * dx + dy * dy;
    int at[4];
    ink_within(&s, (x1 + x2) / 2, (y1 + y2) / 2, sqrtf(len) / 2 + width, at);
    for (int y = at[1]; y < at[3]; y++) for (int x = at[0]; x < at[2]; x++) {
        float px = (float)x + 0.5f - x1, py = (float)y + 0.5f - y1;
        float t = len > 0 ? ink_clamp((px * dx + py * dy) / len, 0, 1) : 0;
        float a = ink_clamp(width / 2 + 0.5f - hypotf(px - t * dx, py - t * dy), 0, 1) * s.alpha;
        if (a > 0) ink_dot(&s, x, y, ink, a);
    }
}
// Part of a ring, clockwise from `from` for `sweep` degrees, as the sun goes round a page.
void bc_ink_arc(uint8_t *rgba, size_t room, uint32_t w, uint32_t h, float cx, float cy, float radius, float width, float from, float sweep, uint32_t rgb, float alpha) {
    InkSheet s;
    if (!ink_sheet(&s, rgba, room, w, h, rgb, alpha) || !(radius > 0 && radius < 1e5f && width > 0 && width < 1e4f && fabsf(cx) < 1e5f && fabsf(cy) < 1e5f && fabsf(from) < 1e6f)) return;
    const float ink[3] = {(float)(rgb >> 16 & 255), (float)(rgb >> 8 & 255), (float)(rgb & 255)};
    int at[4];
    ink_within(&s, cx, cy, radius + width, at);
    for (int y = at[1]; y < at[3]; y++) for (int x = at[0]; x < at[2]; x++) {
        float px = (float)x + 0.5f - cx, py = (float)y + 0.5f - cy;
        float a = ink_clamp(width / 2 + 0.5f - fabsf(hypotf(px, py) - radius), 0, 1) * s.alpha;
        if (a <= 0) continue;
        float t = fmodf(atan2f(py, px) * 57.29578f - from, 360);
        if (t < 0) t += 360;
        if (t <= sweep) ink_dot(&s, x, y, ink, a);
    }
}
// Fills the whole picture with a small one of `side` pixels each way, smoothly. A little noise keeps the steps between its colours from showing.
void bc_ink_field(uint8_t *rgba, size_t room, uint32_t w, uint32_t h, const uint8_t *src, size_t len, uint32_t side) {
    InkSheet s;
    if (!ink_sheet(&s, rgba, room, w, h, 0, 1) || side < 2 || side > 4096 || (uint64_t)side * side * 4 > len) return;
    uint32_t noise = 1;
    for (uint32_t y = 0; y < h; y++) {
        float ty = ink_clamp(((float)y + 0.5f) / (float)h * (float)side - 0.5f, 0, (float)side - 1.001f);
        uint32_t y0 = (uint32_t)ty;
        for (uint32_t x = 0; x < w; x++) {
            float tx = ink_clamp(((float)x + 0.5f) / (float)w * (float)side - 0.5f, 0, (float)side - 1.001f);
            uint32_t x0 = (uint32_t)tx;
            float fx = tx - (float)x0, fy = ty - (float)y0;
            const uint8_t *a = src + ((size_t)y0 * side + x0) * 4, *b = a + (size_t)side * 4;
            uint8_t *p = rgba + ((size_t)y * w + x) * 4;
            noise = noise * 1664525u + 1013904223u;
            float n = (float)(noise >> 16) / 65536.f;
            for (int c = 0; c < 3; c++) p[c] = (uint8_t)ink_clamp((float)a[c] * (1 - fx) * (1 - fy) + (float)a[c + 4] * fx * (1 - fy) + (float)b[c] * (1 - fx) * fy + (float)b[c + 4] * fx * fy + n, 0, 255);
            p[3] = 255;
        }
    }
}
#include "reel.h"
#endif
