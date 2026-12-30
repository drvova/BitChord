// The moving covers' decoder: AVFoundation reads a file's pictures as they are, so they can go into the page like any other.
// It doesn't read pieces of a broadcast (.ts), which a few of the films are: their covers stand still.
#import <AVFoundation/AVFoundation.h>
#include "../audio/film.h"

static bool film_can(void) { return true; }

static bool film_draw(uint32_t which, CMSampleBufferRef sample, uint8_t *back, uint32_t *wide, uint32_t *high) {
    CVPixelBufferRef image = CMSampleBufferGetImageBuffer(sample);
    if (!image || CVPixelBufferGetPlaneCount(image) != 2 || CVPixelBufferLockBaseAddress(image, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) return false;
    bool good = false;
    size_t width = CVPixelBufferGetWidth(image), height = CVPixelBufferGetHeight(image);
    const uint8_t *y = CVPixelBufferGetBaseAddressOfPlane(image, 0), *uv = CVPixelBufferGetBaseAddressOfPlane(image, 1);
    size_t rows = CVPixelBufferGetHeightOfPlane(image, 0), halves = CVPixelBufferGetHeightOfPlane(image, 1);
    size_t row = CVPixelBufferGetBytesPerRowOfPlane(image, 0), half = CVPixelBufferGetBytesPerRowOfPlane(image, 1);
    if (y && uv && width <= 8192 && height <= 8192 && rows >= height && halves >= (height + 1) / 2 && row >= width && half >= (width + 1) / 2 * 2) {
        CFTypeRef matrix = CVBufferCopyAttachment(image, kCVImageBufferYCbCrMatrixKey, NULL);
        FilmYuv in = {.y = y, .u = uv, .v = uv + 1, .y_row = row, .y_step = 1, .uv_row = half, .uv_step = 2, .width = (uint32_t)width, .height = (uint32_t)height,
                      .sd = matrix && CFEqual(matrix, kCVImageBufferYCbCrMatrix_ITU_R_601_4)};
        if (matrix) CFRelease(matrix);
        good = film_fit(which, &in, back, wide, high);
    }
    CVPixelBufferUnlockBaseAddress(image, kCVPixelBufferLock_ReadOnly);
    return good;
}

// Reads the file once. False when there was nothing to read. A piece of a music video begins at `from` in the song; for a film that is -1.
static bool film_round(uint32_t which, NSURL *file, uint8_t **back, int64_t *due, int64_t from) {
    AVURLAsset *asset = [AVURLAsset URLAssetWithURL:file options:nil];
    AVAssetTrack *track = [asset tracksWithMediaType:AVMediaTypeVideo].firstObject;
    AVAssetReader *reader = track ? [AVAssetReader assetReaderWithAsset:asset error:nil] : nil;
    if (!reader) return false;
    AVAssetReaderTrackOutput *out = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:track
        outputSettings:@{(id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange)}];
    out.alwaysCopiesSampleData = NO;
    if (![reader canAddOutput:out]) return false;
    [reader addOutput:out];
    if (![reader startReading]) return false;
    bool some = false;
    double first = -1, last = -1, apart = 1.0 / 24;
    int want;
    while ((want = film_wanted(which)) >= 0) {
        if (!want) { film_sleep(30); *due = film_now(); continue; }
        uint32_t wide, high;
        @autoreleasepool {
            CMSampleBufferRef sample = [out copyNextSampleBuffer];
            if (!sample) break;
            double at = CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(sample));
            // More than 30 a second are left out.
            if (CMSampleBufferGetImageBuffer(sample) && isfinite(at) && (last < 0 || at - last > 1.0 / 31)) {
                if (last >= 0) apart = at - last < .1 ? at - last : .1;
                last = at;
                if (first < 0) first = at;
                if (from >= 0) {
                    // Drawn first, as that takes a moment too, and shown when the song gets there.
                    if (film_draw(which, sample, *back, &wide, &high)) {
                        some = true;
                        if (clip_when(which, from + (int64_t)((at - first) * 1000)) > 0) film_show(which, back, wide, high, film_now() + (int64_t)(apart * 1000));
                    }
                    CFRelease(sample);
                    continue;
                }
                bool good = film_draw(which, sample, *back, &wide, &high);
                int64_t now = film_now();
                // One that took too long moves all that follow.
                if (now - *due > 100) *due = now;
                film_sleep(*due - now);
                *due += (int64_t)(apart * 1000 + .5);
                if (good) { film_show(which, back, wide, high, *due); some = true; }
            }
            CFRelease(sample);
        }
        if (!*back) break;
    }
    [reader cancelReading];
    return some || want < 0;
}

static void *film_thread(void *p) {
    @autoreleasepool {
        NSDictionary *me = CFBridgingRelease(p);
        uint32_t which = [me[@"which"] unsignedIntValue];
        uint8_t *back = malloc((size_t)FILM_SIDE * FILM_SIDE * 4);
        int64_t due = film_now();
        while (back && film_wanted(which) >= 0) {
            bool some;
            if (!me[@"file"]) {
                char path[CLIP_PATH];
                int64_t from;
                int got = clip_next(which, path, &from);
                if (got < 0) break;
                if (got == 0) { film_sleep(20); continue; }
                // One that can't be read is passed over.
                @autoreleasepool { film_round(which, [NSURL fileURLWithPath:@(path)], &back, &due, from); }
                continue;
            }
            @autoreleasepool { some = film_round(which, me[@"file"], &back, &due, -1); }
            if (!some) break;
        }
        film_lose(which);
        free(back);
    }
    return NULL;
}

static bool film_start(uint32_t which, const char *path) {
    NSString *name = [NSString stringWithUTF8String:path];
    if (!name) return false;
    void *me = (void *)CFBridgingRetain(name.length > 0 ? @{@"which": @(which), @"file": [NSURL fileURLWithPath:name]} : @{@"which": @(which)});
    pthread_t thread;
    if (pthread_create(&thread, NULL, film_thread, me) != 0) { (void)CFBridgingRelease(me); return false; }
    pthread_detach(thread);
    return true;
}
