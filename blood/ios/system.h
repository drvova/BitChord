#pragma once
#import <UIKit/UIKit.h>

// In host.m: the open app's handle, or 0, and a frame for it now, which does nothing out of sight.
uint64_t bitchord_app(UIWindow *window);
void bitchord_poke(UIWindow *window);
// The player is open and goes without the clock.
extern bool bitchord_no_clock;

// In system.m: the lock screen, headsets and the time in the background, for as long as the app lives.
void bitchord_watch(UIWindow *window);
// A link or a song from another app. False when it is neither.
bool bitchord_arrive(NSURL *url);
