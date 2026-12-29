#import "BloodViewController.h"
#include "ui_types.h"

// Blood 0.0.26's iOS host leaves these two out. Weak, so that a later host's own take their place.
// A view controller has no click-through window to shape, and `gpu_fence` is not waited on.
__attribute__((weak)) uint64_t blood_ui_set_overlay_hits(uint64_t host, const ClipRect *rects, uint64_t count, uint64_t blocking) {
    (void)host; (void)rects; (void)count; (void)blocking;
    return 1;
}
__attribute__((weak)) uint64_t blood_ui_gpu_fence(uint64_t host, uint64_t token) {
    (void)host; (void)token;
    return 0;
}

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@property(nonatomic) UIWindow *window;
@end

@implementation AppDelegate
- (BOOL)application:(UIApplication *)app didFinishLaunchingWithOptions:(NSDictionary *)options {
    (void)app;
    (void)options;
    // The app keeps its own settings file and never asks the host for a snapshot.
    NSURL *unused = [[NSURL fileURLWithPath:NSTemporaryDirectory()] URLByAppendingPathComponent:@"snapshot"];
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
    self.window.backgroundColor = UIColor.blackColor;
    self.window.rootViewController = [[BloodViewController alloc] initWithSnapshotURL:unused];
    [self.window makeKeyAndVisible];
    return YES;
}
@end

int main(int argc, char **argv) {
    @autoreleasepool { return UIApplicationMain(argc, argv, nil, NSStringFromClass(AppDelegate.class)); }
}
