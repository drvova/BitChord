// Makes the messages the iPhone sends, with the code it makes them with, from what the app says of itself: samples/card.txt and
// samples/queue.txt, which app/apple_tests.blood holds the app to. See run.sh.
#include "../../ios/wire.h"

static NSString *folder;
static NSString *text(NSString *name) { return [NSString stringWithContentsOfFile:[folder stringByAppendingPathComponent:name] encoding:NSUTF8StringEncoding error:NULL]; }
static void save(NSString *name, NSDictionary *what) {
    NSData *all = [NSPropertyListSerialization dataWithPropertyList:what format:NSPropertyListBinaryFormat_v1_0 options:0 error:NULL];
    if (![all writeToFile:[folder stringByAppendingPathComponent:name] atomically:YES]) exit(1);
}
static void put(NSMutableDictionary *m, id key, id value) { [m setObject:value forKey:key]; }
static void check(bool is, const char *what) { if (!is) { fprintf(stderr, "wrong: %s\n", what); exit(1); } }
static WireOrder ask(NSString *what, NSString *value, NSString *card) {
    return wire_order([NSDictionary dictionaryWithObjectsAndKeys:what, @"command", value, @"value", nil], card, 0.5);
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 2) return 2;
        folder = [NSString stringWithUTF8String:argv[1]];
        NSString *card = text(@"card.txt"), *queue = text(@"queue.txt");
        long long now = 1790000000123;
        check(card && queue, "the samples are there");

        // A square with a colour in each corner, and a grey dot that counts for little.
        uint8_t dots[8 * 8 * 4];
        for (int i = 0; i < 64; i++) {
            int right = i % 8 >= 4, low = i / 8 >= 4;
            uint8_t *p = dots + i * 4;
            p[0] = right ? 0 : 200; p[1] = low ? 100 : 0; p[2] = right ? 200 : 0; p[3] = 255;
        }
        NSArray *colors = wire_colors(dots, 8);
        NSData *art = [NSData dataWithBytes:"\xff\xd8 not really a cover" length:22];
        NSDictionary *state = wire_state(card, 0.8, now), *covered = wire_covered(state, art, colors), *later = wire_state(card, 0.8, now + 60000);
        save(@"answer.plist", wire_covered(state, nil, colors));
        save(@"context.plist", covered);
        save(@"nothing.plist", wire_state(@"", 0.8, now));
        NSString *live = @"News\nRadio\n5000\n0\n25605";
        save(@"live.plist", wire_state(live, 1, now));
        NSMutableDictionary *covers = [NSMutableDictionary dictionary];
        put(covers, @2, art);
        put(covers, @3, [NSMutableData dataWithLength:1 << 20]);
        save(@"queue.plist", wire_queue(queue, card, covers, now));
        save(@"empty.plist", wire_queue(@"", @"", nil, now));

        check(wire_same(state, state) && !wire_same(nil, state) && !wire_same(state, covered), "a cover is news");
        // The song goes at one and a quarter: 61 s and a minute later 136 s.
        check(!wire_same(state, later), "a song that stands still for a minute is news");
        NSString *on = [card stringByReplacingOccurrencesOfString:@"\n61\n" withString:@"\n136\n"];
        check(wire_same(state, wire_state(on, 0.8, now + 60000)), "a song that goes on is no news");
        check(!wire_same(state, wire_state(card, 0.7, now)), "the volume is news");
        check(wire_same(wire_state(live, 1, now), wire_state(live, 1, now + 60000)), "a broadcast that goes on is no news");

        // More text than a message holds.
        NSMutableString *more = [NSMutableString stringWithString:@"0"], *name = [NSMutableString string];
        for (int i = 0; i < 300; i++) [name appendString:@"🌙"];
        for (int i = 0; i < 32; i++) {
            // Each its own, as what is there twice goes once.
            NSMutableData *cover = [NSMutableData dataWithLength:6 << 10];
            ((uint8_t *)cover.mutableBytes)[i] = 1;
            put(covers, @(i), cover);
            [more appendFormat:@"\n%d\t%d %@\t%d. %@", i, i, name, i, name];
        }
        NSData *big = [NSPropertyListSerialization dataWithPropertyList:wire_queue(more, card, covers, now) format:NSPropertyListBinaryFormat_v1_0 options:0 error:NULL];
        printf("a long queue is %lu bytes\n", (unsigned long)big.length);
        check(big.length > 40000 && big.length < 65536, "a long queue fits a message");

        check(ask(@"toggle", @"", card).order == WIRE_PAUSE && ask(@"toggle", @"", @"a\nb\n1\n2\n0").order == WIRE_PLAY, "toggle");
        check(ask(@"next", @"", card).order == WIRE_NEXT && ask(@"previous", @"", card).order == WIRE_BACK && ask(@"like", @"", card).order == WIRE_LIKE, "buttons");
        check(ask(@"shuffle", @"", card).order == WIRE_SHUFFLE && ask(@"repeat", @"", card).order == WIRE_REPEAT && ask(@"queue", @"", card).order == WIRE_QUEUE, "modes");
        check(ask(@"seek", @"90500", card).order == WIRE_SEEK && ask(@"seek", @"90500", card).value == 90.5 && ask(@"skip_to", @"3", card).order == WIRE_JUMP && ask(@"skip_to", @"3", card).value == 3, "places");
        check(ask(@"seek", @"-1", card).order == WIRE_LOOK && ask(@"seek", @"", card).order == WIRE_LOOK && ask(@"next", @"", @"").order == WIRE_LOOK && ask(@"what", @"", card).order == WIRE_LOOK, "nonsense");
        check(ask(@"volume", @"2", @"").value == 0.625 && ask(@"volume", @"-99", card).value == 0 && ask(@"volume", @"99", card).value == 1 && ask(@"volume", @"", card).order == WIRE_LOOK, "volume");
        NSMutableDictionary *odd = [NSMutableDictionary dictionary];
        put(odd, @"command", @1);
        check(wire_order(odd, card, 0.5).order == WIRE_LOOK, "a command that is no text");
        put(odd, @"command", @"seek");
        put(odd, @"value", @1);
        check(wire_order(odd, card, 0.5).order == WIRE_LOOK, "a value that is no text");
        // What watchos/tests sends, if it has run before.
        NSArray *sent = [NSArray arrayWithContentsOfFile:[folder stringByAppendingPathComponent:@"commands.plist"]];
        const uint32_t want[] = { WIRE_LOOK, WIRE_PAUSE, WIRE_LIKE, WIRE_SHUFFLE, WIRE_REPEAT, WIRE_SEEK, WIRE_JUMP, WIRE_VOLUME, WIRE_NEXT, WIRE_BACK, WIRE_QUEUE };
        check(sent.count == sizeof want / sizeof *want, "the watch's commands are there");
        for (NSUInteger i = 0; i < sent.count; i++) check(wire_order([sent objectAtIndex:i], card, 0.5).order == want[i], "the phone knows what the watch asks");
    }
    return 0;
}
