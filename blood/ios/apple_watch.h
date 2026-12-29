#pragma once
#import <UIKit/UIKit.h>

// In apple_watch.m, for system.m. `order` does what `order:at:` does there, and looks again.
void bitchord_wrist_open(UIWindow *window, void (^order)(uint32_t order, double value));
// What is playing now, `Phone.card`, and its cover once there is one.
void bitchord_wrist_show(NSString *card, UIImage *cover);
