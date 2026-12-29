// Blood's iOS host, with what version 0.0.26 leaves out of it. The Metal renderer under it can do all
// of this, but only the host can tell which renderer a handle means, so it is included, not linked.
#include "BloodViewController.m"

uint64_t blood_ui_image(uint64_t host, uint64_t image, const uint8_t *rgba, uint64_t len, uint64_t w, uint64_t h) {
    BloodSurface *s = surface(host);
    if (!s || !s.renderer || image > UINT32_MAX || w > UINT32_MAX || h > UINT32_MAX) return 0;
    return ui_metal_upload_image(s.renderer, (uint32_t)image, rgba, len, (uint32_t)w, (uint32_t)h);
}

uint64_t blood_ui_image_release(uint64_t host, uint64_t image) {
    BloodSurface *s = surface(host);
    if (!s || !s.renderer || image == 0 || image > UINT32_MAX) return 0;
    ui_metal_release_image(s.renderer, (uint32_t)image);
    return 1;
}

// `spec` is a file in the app bundle, as it is an asset on Android.
uint64_t blood_ui_font(uint64_t host, uint64_t face, const uint8_t *spec, uint64_t len, uint64_t weight) {
    BloodSurface *s = surface(host);
    if (!s || !s.renderer || face > 255 || !spec) return 0;
    NSString *name = [[NSString alloc] initWithBytes:spec length:len encoding:NSUTF8StringEncoding];
    if (!name) return 0;
    NSData *path = [[NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:name] dataUsingEncoding:NSUTF8StringEncoding];
    return ui_metal_register_face(s.renderer, (uint32_t)face, path.bytes, path.length, (uint32_t)(weight > 3 ? 3 : weight));
}

uint64_t blood_ui_window_display(uint64_t host, DisplayMetrics *out, uint64_t n) {
    BloodSurface *s = surface(host);
    if (!s || !out || n < 1) return 0;
    *out = (DisplayMetrics){ .scale = (float)s.scale };
    return 1;
}

// A view controller has no click-through window to shape, and the fence is not waited on.
uint64_t blood_ui_set_overlay_hits(uint64_t host, const ClipRect *rects, uint64_t count, uint64_t blocking) {
    (void)host; (void)rects; (void)count; (void)blocking;
    return 1;
}
uint64_t blood_ui_gpu_fence(uint64_t host, uint64_t token) {
    (void)host; (void)token;
    return 0;
}

// What system.m needs of the surface. A window is asked for by the view it shows.
#include "system.h"

static BloodSurface *shown(UIView *view) {
    if ([view isKindOfClass:BloodSurface.class]) return (BloodSurface *)view;
    for (UIView *v in view.subviews) {
        BloodSurface *s = shown(v);
        if (s) return s;
    }
    return nil;
}
uint64_t bitchord_app(UIWindow *window) { return shown(window).handle; }
void bitchord_poke(UIWindow *window) {
    BloodSurface *s = shown(window);
    if (s) [s send:Tick mods:0 a:fixed(s.size.width) b:fixed(s.size.height) text:nil];
}
