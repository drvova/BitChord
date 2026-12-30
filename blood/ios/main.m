#import "BloodViewController.h"
#include "system.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

// The player may go without the clock: system.m says when.
@interface AppViewController : BloodViewController
@end
@implementation AppViewController
- (BOOL)prefersStatusBarHidden { return bitchord_no_clock; }
@end

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@property(nonatomic) UIWindow *window;
@end

@implementation AppDelegate
- (BOOL)application:(UIApplication *)app didFinishLaunchingWithOptions:(NSDictionary *)options {
    (void)app;
    (void)options;
    // iOS has no file of trusted certificates to read, so the app brings one: see ios/build.sh.
    setenv("BITCHORD_ROOTS", [NSBundle.mainBundle pathForResource:@"cert" ofType:@"pem"].fileSystemRepresentation ?: "", 1);
    setenv("BITCHORD_FONTS", [NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:@"fonts"].fileSystemRepresentation ?: "", 1);
    // The app keeps its own settings file and never asks the host for a snapshot.
    NSURL *unused = [[NSURL fileURLWithPath:NSTemporaryDirectory()] URLByAppendingPathComponent:@"snapshot"];
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
    self.window.backgroundColor = UIColor.blackColor;
    self.window.rootViewController = [[AppViewController alloc] initWithSnapshotURL:unused];
    [self.window makeKeyAndVisible];
    bitchord_watch(self.window);
    return YES;
}
- (BOOL)application:(UIApplication *)app openURL:(NSURL *)url options:(NSDictionary<UIApplicationOpenURLOptionsKey, id> *)options {
    (void)app;
    (void)options;
    return bitchord_arrive(url);
}
@end

// Opens a link in the app that handles it, or in Safari.
bool bitchord_open_url(const char *url) {
    NSURL *link = [NSURL URLWithString:@(url)];
    if (!link) return false;
    [UIApplication.sharedApplication openURL:link options:@{} completionHandler:nil];
    return true;
}

// Keeps a picture or a film among the photos, or shows iOS's own sheet to pass it on with.
bool bitchord_hand(const char *path, bool keep) {
    NSString *file = @(path);
    bool link = [file hasPrefix:@"https://"] || [file hasPrefix:@"bitchord://"];
    if (link ? keep : !file || ![NSFileManager.defaultManager isReadableFileAtPath:file]) return false;
    if (keep) {
        if ([file.pathExtension isEqualToString:@"mp4"]) {
            if (!UIVideoAtPathIsCompatibleWithSavedPhotosAlbum(file)) return false;
            UISaveVideoAtPathToSavedPhotosAlbum(file, nil, nil, nil);
            return true;
        }
        UIImage *picture = [UIImage imageWithContentsOfFile:file];
        if (picture) UIImageWriteToSavedPhotosAlbum(picture, nil, nil, nil);
        return picture != nil;
    }
    UIViewController *over = ((AppDelegate *)UIApplication.sharedApplication.delegate).window.rootViewController;
    if (!over) return false;
    UIActivityViewController *sheet = [[UIActivityViewController alloc] initWithActivityItems:@[ link ? [NSURL URLWithString:file] ?: file : [NSURL fileURLWithPath:file] ] applicationActivities:nil];
    // An iPad shows it in a bubble that has to come from somewhere.
    sheet.popoverPresentationController.sourceView = over.view;
    sheet.popoverPresentationController.sourceRect = CGRectMake(CGRectGetMidX(over.view.bounds), CGRectGetMaxY(over.view.bounds) - 80, 1, 1);
    dispatch_async(dispatch_get_main_queue(), ^{ [over presentViewController:sheet animated:YES completion:nil]; });
    return true;
}

// Shows the Files app's own page, and takes what is chosen there like a file that was opened with the app.
@interface BitChordChooser : NSObject <UIDocumentPickerDelegate>
@end
@implementation BitChordChooser
- (void)documentPicker:(UIDocumentPickerViewController *)page didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls {
    (void)page;
    if (urls.firstObject) bitchord_arrive(urls.firstObject);
}
@end
bool bitchord_choose(void) {
    static BitChordChooser *chooser;
    if (!chooser) chooser = [BitChordChooser new];
    UIViewController *over = ((AppDelegate *)UIApplication.sharedApplication.delegate).window.rootViewController;
    if (!over || over.presentedViewController) return false;
    UIDocumentPickerViewController *page = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeText, UTTypeXML, UTTypeJSON, UTTypePlaylist, UTTypeData ]];
    page.delegate = chooser;
    dispatch_async(dispatch_get_main_queue(), ^{ [over presentViewController:page animated:YES completion:nil]; });
    return true;
}

int main(int argc, char **argv) {
    @autoreleasepool { return UIApplicationMain(argc, argv, nil, NSStringFromClass(AppDelegate.class)); }
}
