#include "wire.h"
#include <math.h>

// The iPhone's own buttons have as many steps.
static const double STEPS = 16;
// A message may have 65,536 bytes. What the words leave is for covers.
static const NSUInteger COVERS = 40 << 10, LETTERS = 120;

// No brackets on dictionaries and arrays in this file: on Linux, where it is tested, the runtime has none.
static void put(NSMutableDictionary *m, id key, id value) { [m setObject:value forKey:key]; }
static NSNumber *yes(bool is) { return [NSNumber numberWithBool:is]; }
static NSArray *lines_of(NSString *text) { return [text componentsSeparatedByString:@"\n"]; }
// Title, artist and length, as android/.../Watch.java has it.
static NSString *song_of(NSArray *card) { return [[NSArray arrayWithObjects:[card objectAtIndex:0], [card objectAtIndex:1], [card objectAtIndex:3], nil] componentsJoinedByString:@"\n"]; }

NSDictionary *wire_state(NSString *card, double volume, long long now) {
    NSArray *lines = lines_of(card);
    bool there = lines.count == 5;
    NSMutableDictionary *m = [NSMutableDictionary dictionary];
    put(m, @"path", @"now_playing");
    put(m, @"has_track", yes(there));
    put(m, @"position_at", @(now));
    put(m, @"volume", @((int)lrint(fmin(fmax(volume, 0), 1) * STEPS)));
    put(m, @"volume_max", @((int)STEPS));
    if (!there) return m;
    int bits = [[lines objectAtIndex:4] intValue], speed = bits >> 8 & 0xff;
    bool live = bits & 4;
    put(m, @"media_id", song_of(lines));
    put(m, @"title", [lines objectAtIndex:0]);
    put(m, @"artist", [lines objectAtIndex:1]);
    put(m, @"playing", yes(bits & 1));
    put(m, @"advancing", yes((bits & 1) && !(bits & 2)));
    put(m, @"position_ms", @([[lines objectAtIndex:2] longLongValue] * 1000));
    put(m, @"duration_ms", @(live ? 0LL : [[lines objectAtIndex:3] longLongValue] * 1000));
    put(m, @"speed", @(speed ? speed / 100.0 : 1.0));
    // Back also returns to the start of the first song.
    put(m, @"has_previous", yes(true));
    put(m, @"has_next", yes(bits & 64));
    // A broadcast is nothing to keep.
    put(m, @"can_like", yes(!live));
    put(m, @"liked", yes(bits & 128));
    put(m, @"shuffle", yes(bits & 8));
    put(m, @"repeat", @(bits & 32 ? 1 : bits & 16 ? 2 : 0));
    return m;
}

NSDictionary *wire_covered(NSDictionary *state, NSData *art, NSArray *colors) {
    if (![state objectForKey:@"media_id"]) return state;
    NSMutableDictionary *m = [NSMutableDictionary dictionaryWithDictionary:state];
    put(m, @"art_id", [state objectForKey:@"media_id"]);
    if (colors) put(m, @"colors", colors);
    if (art) put(m, @"art", art);
    return m;
}

bool wire_same(NSDictionary *was, NSDictionary *now) {
    if (!was || !now) return was == now;
    NSArray *moving = [NSArray arrayWithObjects:@"position_ms", @"position_at", nil];
    NSMutableDictionary *a = [NSMutableDictionary dictionaryWithDictionary:was], *b = [NSMutableDictionary dictionaryWithDictionary:now];
    [a removeObjectsForKeys:moving];
    [b removeObjectsForKeys:moving];
    if (![a isEqualToDictionary:b]) return false;
    // Of a broadcast nobody sees how far it is.
    if ([[was objectForKey:@"duration_ms"] longLongValue] == 0) return true;
    double ran = [[was objectForKey:@"advancing"] boolValue] ? ([[now objectForKey:@"position_at"] doubleValue] - [[was objectForKey:@"position_at"] doubleValue]) * [[was objectForKey:@"speed"] doubleValue] : 0;
    return fabs([[was objectForKey:@"position_ms"] doubleValue] + ran - [[now objectForKey:@"position_ms"] doubleValue]) < 1500;
}

// Not in the middle of a letter that takes several numbers, as an emoji does.
static NSString *cut(NSString *text) {
    if (text.length <= LETTERS) return text;
    return [text substringToIndex:[text rangeOfComposedCharacterSequenceAtIndex:LETTERS].location];
}

NSDictionary *wire_queue(NSString *queue, NSString *card, NSDictionary *covers, long long now) {
    NSArray *lines = lines_of(queue), *song = lines_of(card);
    NSMutableArray *rows = [NSMutableArray array];
    NSUInteger left = COVERS;
    for (NSUInteger i = 1; i < lines.count; i++) {
        NSArray *cells = [[lines objectAtIndex:i] componentsSeparatedByString:@"\t"];
        if (cells.count != 3) continue;
        NSMutableDictionary *row = [NSMutableDictionary dictionary];
        NSNumber *at = @([[cells objectAtIndex:0] intValue]);
        put(row, @"index", at);
        put(row, @"title", cut([cells objectAtIndex:1]));
        put(row, @"artist", cut([cells objectAtIndex:2]));
        NSData *art = [covers objectForKey:at];
        if (art.length && art.length <= left) { left -= art.length; put(row, @"art", art); }
        [rows addObject:row];
    }
    NSMutableDictionary *m = [NSMutableDictionary dictionary];
    put(m, @"path", @"queue");
    put(m, @"items", rows);
    put(m, @"current_index", @([[lines objectAtIndex:0] intValue]));
    put(m, @"queue_media_id", song.count == 5 ? song_of(song) : @"");
    put(m, @"position_at", @(now));
    return m;
}

WireOrder wire_order(NSDictionary *message, NSString *card, double volume) {
    WireOrder none = { WIRE_LOOK, 0 };
    NSString *what = [message objectForKey:@"command"], *value = [message objectForKey:@"value"];
    if (![what isKindOfClass:[NSString class]]) return none;
    double n = [value isKindOfClass:[NSString class]] && value.length ? value.doubleValue : NAN;
    NSArray *lines = lines_of(card);
    if ([what isEqualToString:@"volume"]) {
        if (!isfinite(n)) return none;
        return (WireOrder){ WIRE_VOLUME, fmin(fmax(lrint(volume * STEPS) + n, 0), STEPS) / STEPS };
    }
    // The rest is about a song.
    if (lines.count != 5) return none;
    if ([what isEqualToString:@"toggle"]) return (WireOrder){ [[lines objectAtIndex:4] intValue] & 1 ? WIRE_PAUSE : WIRE_PLAY, 0 };
    if ([what isEqualToString:@"next"]) return (WireOrder){ WIRE_NEXT, 0 };
    if ([what isEqualToString:@"previous"]) return (WireOrder){ WIRE_BACK, 0 };
    if ([what isEqualToString:@"like"]) return (WireOrder){ WIRE_LIKE, 0 };
    if ([what isEqualToString:@"shuffle"]) return (WireOrder){ WIRE_SHUFFLE, 0 };
    if ([what isEqualToString:@"repeat"]) return (WireOrder){ WIRE_REPEAT, 0 };
    if ([what isEqualToString:@"queue"]) return (WireOrder){ WIRE_QUEUE, 0 };
    if ([what isEqualToString:@"seek"] && n >= 0) return (WireOrder){ WIRE_SEEK, n / 1000 };
    if ([what isEqualToString:@"skip_to"] && n >= 0) return (WireOrder){ WIRE_JUMP, n };
    return none;
}

// The mean, in which a strong colour counts for more than a grey: `blend` in Watch.java.
NSArray *wire_colors(const uint8_t *rgba, size_t side) {
    NSMutableArray *out = [NSMutableArray array];
    size_t half = side / 2;
    for (size_t corner = 0; corner < 4; corner++) {
        double r = 0, g = 0, b = 0, all = 0;
        for (size_t y = corner / 2 * half; y < (corner / 2 + 1) * half; y++) for (size_t x = corner % 2 * half; x < (corner % 2 + 1) * half; x++) {
            const uint8_t *p = rgba + (y * side + x) * 4;
            double weight = 8 + fmax(p[0], fmax(p[1], p[2])) - fmin(p[0], fmin(p[1], p[2]));
            r += p[0] * weight; g += p[1] * weight; b += p[2] * weight; all += weight;
        }
        if (all == 0) return nil;
        [out addObject:@((long long)(0xff000000u | (uint32_t)(r / all) << 16 | (uint32_t)(g / all) << 8 | (uint32_t)(b / all)))];
    }
    return out;
}
