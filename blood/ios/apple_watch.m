// The Apple Watch's side of the app: tells it what is playing and does what it asks, as Watch.java does for Wear OS. The app
// there is in watchos/, and wire.m has the words. State goes as the application context, of which iOS keeps the last for a
// watch that isn't looking. What the watch asks comes as a message, for which iOS wakes this app when it is suspended.
#include "apple_watch.h"
#include "system.h"
#include "wire.h"
#include <math.h>
#import <AVFoundation/AVFoundation.h>
#import <WatchConnectivity/WatchConnectivity.h>

// In main.blood.
extern double bitchord_ios_volume(uint64_t handle);
extern void bitchord_ios_turn(uint64_t handle, double to);
extern uint64_t bitchord_ios_queue(uint64_t handle, uint8_t *out, size_t len);
extern uint64_t bitchord_ios_cover(uint64_t handle, uint64_t at, uint8_t *out, size_t len);

// The sides of the covers in pixels and what they may weigh, and how many rows of the queue get one: Rows.java.
static const CGFloat ART = 240, ROW_ART = 96;
static const NSUInteger ART_BYTES = 40 << 10, ROW_BYTES = 6 << 10, ROWS = 12;

static long long now_ms(void) { return (long long)(NSDate.date.timeIntervalSince1970 * 1000); }

// The middle of a cover, `side` pixels across.
static UIImage *square(UIImage *cover, CGFloat side) {
    CGSize size = cover.size;
    if (size.width < 1 || size.height < 1) return nil;
    UIGraphicsImageRendererFormat *format = [UIGraphicsImageRendererFormat new];
    format.scale = 1;
    format.opaque = YES;
    CGFloat by = side / fmin(size.width, size.height), w = size.width * by, h = size.height * by;
    UIGraphicsImageRenderer *paper = [[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(side, side) format:format];
    return [paper imageWithActions:^(UIGraphicsImageRendererContext *c) { (void)c; [cover drawInRect:CGRectMake((side - w) / 2, (side - h) / 2, w, h)]; }];
}
static NSData *jpeg(UIImage *image, NSUInteger most) {
    for (double quality = .85; image && quality > .2; quality -= .15) {
        NSData *data = UIImageJPEGRepresentation(image, quality);
        if (data.length && data.length <= most) return data;
    }
    return nil;
}
static NSArray *colors(UIImage *image) {
    enum { SIDE = 64 };
    NSMutableData *dots = [NSMutableData dataWithLength:SIDE * SIDE * 4];
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef c = CGBitmapContextCreate(dots.mutableBytes, SIDE, SIDE, 8, SIDE * 4, space, (uint32_t)kCGImageAlphaNoneSkipLast | (uint32_t)kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(space);
    if (!c) return nil;
    CGContextDrawImage(c, CGRectMake(0, 0, SIDE, SIDE), image.CGImage);
    CGContextRelease(c);
    return wire_colors(dots.bytes, SIDE);
}

// Main thread only, but for what WatchConnectivity calls.
@interface BitChordWrist : NSObject <WCSessionDelegate>
@property(nonatomic, weak) UIWindow *window;
@property(nonatomic, copy) void (^order)(uint32_t, double);
@property(nonatomic) NSString *card, *artOf;
@property(nonatomic) NSData *art;
@property(nonatomic) NSArray *colors;
@property(nonatomic) NSDictionary *said;
@property(nonatomic) NSCache<NSString *, NSData *> *known;
@property(nonatomic) int asked;
@property(nonatomic) BOOL fresh;
@end

@implementation BitChordWrist
- (WCSession *)line {
    WCSession *s = WCSession.defaultSession;
    return s.activationState == WCSessionActivationStateActivated && s.paired && s.watchAppInstalled ? s : nil;
}

- (NSDictionary *)state {
    uint64_t app = bitchord_app(_window);
    NSDictionary *state = wire_state(app && _card ? _card : @"", app ? bitchord_ios_volume(app) : 0, now_ms());
    return _art ? wire_covered(state, nil, _colors) : state;
}

// Several times a second. The watch is only told what it can't work out.
- (void)show:(NSString *)card cover:(UIImage *)cover {
    _card = card;
    WCSession *line = self.line;
    if (!line) { _said = nil; return; }
    NSString *song = wire_state(card ?: @"", 0, 0)[@"media_id"];
    if (!song || ![song isEqualToString:_artOf]) { _artOf = song; _art = nil; _colors = nil; }
    if (song && !_art && cover) {
        UIImage *small = square(cover, ART);
        _art = jpeg(small, ART_BYTES);
        _colors = _art ? colors(small) : nil;
    }
    NSDictionary *state = self.state;
    if (wire_same(_said, state)) return;
    if ([line updateApplicationContext:_art ? wire_covered(state, _art, _colors) : state error:nil]) _said = state;
}

- (void)obey:(NSDictionary *)message reply:(void (^)(NSDictionary *))reply {
    uint64_t app = bitchord_app(_window);
    double volume = app ? bitchord_ios_volume(app) : 0;
    WireOrder o = wire_order(message, app && _card ? _card : @"", volume);
    // What was asked for takes a moment, and iOS may suspend the app again as soon as it has answered.
    UIApplication *phone = UIApplication.sharedApplication;
    __block UIBackgroundTaskIdentifier task = [phone beginBackgroundTaskWithName:@"watch" expirationHandler:^{ [phone endBackgroundTask:task]; task = UIBackgroundTaskInvalid; }];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 9 * (int64_t)NSEC_PER_SEC), dispatch_get_main_queue(), ^{ if (task != UIBackgroundTaskInvalid) { [phone endBackgroundTask:task]; task = UIBackgroundTaskInvalid; } });
    if (o.order == WIRE_QUEUE) {
        NSString *queue = [self queue:app];
        reply(wire_queue(queue, _card, [self covers:queue], now_ms()));
        _fresh = NO;
        [self paint:queue asked:++_asked since:now_ms()];
        return;
    }
    if (o.order == WIRE_VOLUME) { bitchord_ios_turn(app, o.value); o.order = WIRE_LOOK; }
    // Out of sight iOS may say no, for another app's music, say. Then nothing is to look as if it played.
    if (o.order == WIRE_PLAY && phone.applicationState == UIApplicationStateBackground && ![AVAudioSession.sharedInstance setActive:YES error:nil]) o.order = WIRE_LOOK;
    if (app) _order(o.order, o.value);
    reply(self.state);
}

- (NSString *)queue:(uint64_t)app {
    NSMutableData *raw = [NSMutableData dataWithLength:64 << 10];
    return [[NSString alloc] initWithBytes:raw.mutableBytes length:bitchord_ios_queue(app, raw.mutableBytes, raw.length) encoding:NSUTF8StringEncoding];
}
// The first rows that get a cover: their places by the song they show.
- (void)rows:(NSString *)queue each:(void (^)(NSNumber *at, NSString *song, BOOL *stop))each {
    NSUInteger seen = 0;
    BOOL stop = NO;
    for (NSDictionary *row in wire_queue(queue, _card, nil, 0)[@"items"]) {
        if (seen++ == ROWS || stop) return;
        each(row[@"index"], [NSString stringWithFormat:@"%@\n%@", row[@"title"], row[@"artist"]], &stop);
    }
}
- (NSDictionary *)covers:(NSString *)queue {
    NSMutableDictionary *covers = [NSMutableDictionary dictionary];
    [self rows:queue each:^(NSNumber *at, NSString *song, BOOL *stop) { (void)stop; NSData *art = [self.known objectForKey:song]; if (art.length) covers[at] = art; }];
    return covers;
}
// Covers from the network take a while, so the queue goes out without them and then once more. One is made at a time: the
// app draws in between.
- (void)paint:(NSString *)queue asked:(int)asked since:(long long)since {
    // The watch has asked again.
    if (asked != _asked) return;
    uint64_t app = bitchord_app(_window);
    if (!app || !queue.length) return;
    __block BOOL waiting = NO, painted = NO;
    [self rows:queue each:^(NSNumber *at, NSString *song, BOOL *stop) {
        if ([self.known objectForKey:song]) return;
        NSMutableData *raw = [NSMutableData dataWithLength:4 << 20];
        uint8_t *bytes = raw.mutableBytes;
        uint64_t n = bitchord_ios_cover(app, at.unsignedIntegerValue, bytes, raw.length);
        // `Phone.row_cover`: 0 for one that is still coming.
        if (n && bytes[0] == 0) { waiting = YES; return; }
        UIImage *image = n > 1 ? [UIImage imageWithData:[NSData dataWithBytes:bytes + 1 length:n - 1]] : nil;
        // An empty one is a song without.
        [self.known setObject:(image ? jpeg(square(image, ROW_ART), ROW_BYTES) : nil) ?: [NSData data] forKey:song];
        *stop = painted = self.fresh = YES;
    }];
    if ((waiting || painted) && now_ms() - since < 8000) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (painted ? 5 : 100) * (int64_t)NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [self paint:queue asked:asked since:since]; });
        return;
    }
    NSDictionary *covers = [self covers:queue];
    if (_fresh && covers.count && self.line.reachable) [self.line sendMessage:wire_queue(queue, _card, covers, now_ms()) replyHandler:nil errorHandler:nil];
}

// These come on another thread.
- (void)session:(WCSession *)session didReceiveMessage:(NSDictionary<NSString *, id> *)message replyHandler:(void (^)(NSDictionary<NSString *, id> *))reply {
    (void)session;
    dispatch_async(dispatch_get_main_queue(), ^{ [self obey:message reply:reply]; });
}
- (void)session:(WCSession *)session activationDidCompleteWithState:(WCSessionActivationState)state error:(NSError *)error {
    (void)session; (void)state; (void)error;
}
// Another watch, or the app was installed there just now: it hasn't heard anything.
- (void)sessionWatchStateDidChange:(WCSession *)session { (void)session; dispatch_async(dispatch_get_main_queue(), ^{ self.said = nil; }); }
- (void)sessionDidBecomeInactive:(WCSession *)session { (void)session; }
- (void)sessionDidDeactivate:(WCSession *)session { [session activateSession]; }
@end

static BitChordWrist *wrist;
void bitchord_wrist_open(UIWindow *window, void (^order)(uint32_t, double)) {
    // An iPad has no watch.
    if (wrist || !WCSession.isSupported) return;
    wrist = [BitChordWrist new];
    wrist.window = window;
    wrist.order = order;
    wrist.known = [NSCache new];
    wrist.known.countLimit = 48;
    WCSession.defaultSession.delegate = wrist;
    [WCSession.defaultSession activateSession];
}
void bitchord_wrist_show(NSString *card, UIImage *cover) { [wrist show:card cover:cover]; }
