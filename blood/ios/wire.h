#pragma once
#import <Foundation/Foundation.h>

// What the iPhone and the Apple Watch say to each other: dictionaries with the names of the Wear OS app's WearProtocol.kt.
// watchos/model reads them. Nothing here needs a phone, so watchos/tests can make samples with it anywhere.

// What the phone is asked for. The numbers are `Order` in app/phone.blood, but for the last two, which are no orders there.
enum { WIRE_LOOK = 0, WIRE_PLAY = 1, WIRE_PAUSE = 2, WIRE_NEXT = 3, WIRE_BACK = 4, WIRE_SEEK = 5, WIRE_SHUFFLE = 7, WIRE_REPEAT = 8, WIRE_JUMP = 9, WIRE_LIKE = 11, WIRE_VOLUME = 100, WIRE_QUEUE = 101 };
typedef struct { uint32_t order; double value; } WireOrder;

// What is playing, from `Phone.card` and the volume from 0 to 1. `now` is in milliseconds since 1970.
NSDictionary *wire_state(NSString *card, double volume, long long now);
// The same with its cover, from which `colors` were taken. Without `art` it only says which cover it has.
NSDictionary *wire_covered(NSDictionary *state, NSData *art, NSArray *colors);
// Whether the watch, told `was`, works out `now` by itself.
bool wire_same(NSDictionary *was, NSDictionary *now);
// The queue around the song, from `Phone.queue`. `covers` are by the song's place, and only as many go as a message holds.
NSDictionary *wire_queue(NSString *queue, NSString *card, NSDictionary *covers, long long now);
// What a message from the watch asks for.
WireOrder wire_order(NSDictionary *message, NSString *card, double volume);
// The four corners' colours, ARGB, of a square of RGBA pixels.
NSArray *wire_colors(const uint8_t *rgba, size_t side);
