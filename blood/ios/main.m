#import "BloodViewController.h"
#include "system.h"

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@property(nonatomic) UIWindow *window;
@end

@implementation AppDelegate
- (BOOL)application:(UIApplication *)app didFinishLaunchingWithOptions:(NSDictionary *)options {
    (void)app;
    (void)options;
    // iOS has no file of trusted certificates to read, so the app brings one: see ios/build.sh.
    setenv("BITCHORD_ROOTS", [NSBundle.mainBundle pathForResource:@"cert" ofType:@"pem"].fileSystemRepresentation ?: "", 1);
    // The app keeps its own settings file and never asks the host for a snapshot.
    NSURL *unused = [[NSURL fileURLWithPath:NSTemporaryDirectory()] URLByAppendingPathComponent:@"snapshot"];
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
    self.window.backgroundColor = UIColor.blackColor;
    self.window.rootViewController = [[BloodViewController alloc] initWithSnapshotURL:unused];
    [self.window makeKeyAndVisible];
    bitchord_watch(self.window);
    return YES;
}
@end

// Opens a link in the app that handles it, or in Safari.
bool bitchord_open_url(const char *url) {
    NSURL *link = [NSURL URLWithString:@(url)];
    if (!link) return false;
    [UIApplication.sharedApplication openURL:link options:@{} completionHandler:nil];
    return true;
}

int main(int argc, char **argv) {
    @autoreleasepool { return UIApplicationMain(argc, argv, nil, NSStringFromClass(AppDelegate.class)); }
}
