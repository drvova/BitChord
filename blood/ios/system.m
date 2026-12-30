// What the app is to the rest of the phone: the music on the lock screen and with the screen off, and
// Google's sign-in page. The Android counterparts are in android/java.
#include "system.h"
#include "apple_watch.h"
#import <AVFoundation/AVFoundation.h>
#import <MediaPlayer/MediaPlayer.h>
#import <Network/Network.h>
#import <WebKit/WebKit.h>
#include <stdatomic.h>
#include <string.h>
#ifdef BITCHORD_DISCORD
#import <Security/Security.h>
#include "discord.h"
#endif

// In main.blood.
extern void bitchord_ios_beat(uint64_t handle, uint32_t order, double seconds);
extern uint64_t bitchord_ios_card(uint64_t handle, uint8_t *out, size_t len);
extern bool bitchord_ios_bright(uint64_t handle);
extern uint64_t bitchord_ios_window(uint64_t handle);
extern uint64_t bitchord_ios_icon(uint64_t handle, const uint8_t *now, size_t len, uint8_t *out, size_t room);
extern uint64_t bitchord_ios_picture(uint64_t handle, uint8_t *out, size_t len);
extern uint64_t bitchord_ios_work(uint64_t handle, uint32_t news, uint8_t *out, size_t len);
extern bool bitchord_ios_arrive(uint64_t handle, const uint8_t *text, size_t len);
extern uint64_t bitchord_ios_discord(uint64_t handle, uint32_t news, int64_t now, uint8_t *out, size_t len);

// `Order` in app/phone.blood.
enum { NONE, PLAY, PAUSE, NEXT, BACK, SEEK, HUSH, METERED = 10 };

// The player goes without the clock: main.m.
bool bitchord_no_clock;

// The network is one that is paid by the byte. Another thread finds that out.
static atomic_bool expensive;
// There is none.
static atomic_bool gone;

// What another app opened with this one, until the app is up to hear of it. Main thread only.
static NSString *arrival;
static int arrivals;
bool bitchord_arrive(NSURL *url) {
    if ([url.scheme.lowercaseString isEqualToString:@"bitchord"]) { arrivals++; arrival = url.absoluteString; return true; }
    if (!url.isFileURL) return false;
    int mine = ++arrivals;
    // Leave to read it ends, and a song is read for as long as it plays: so it is copied, in place of the last one. It may have to come out of iCloud first.
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSFileManager *files = NSFileManager.defaultManager;
        NSURL *home = [[files URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject URLByAppendingPathComponent:@"opened"];
        NSURL *dir = [home URLByAppendingPathComponent:NSUUID.UUID.UUIDString], *to = [dir URLByAppendingPathComponent:url.lastPathComponent];
        bool open = [url startAccessingSecurityScopedResource];
        __block bool got = false;
        [files createDirectoryAtURL:dir withIntermediateDirectories:YES attributes:nil error:nil];
        [[NSFileCoordinator new] coordinateReadingItemAtURL:url options:0 error:nil byAccessor:^(NSURL *from) { got = [files copyItemAtURL:from toURL:to error:nil]; }];
        if (open) [url stopAccessingSecurityScopedResource];
        dispatch_async(dispatch_get_main_queue(), ^{
            if (mine != arrivals) { [files removeItemAtURL:dir error:nil]; return; }
            for (NSURL *old in [files contentsOfDirectoryAtURL:home includingPropertiesForKeys:nil options:0 error:nil])
                if (![old.lastPathComponent isEqualToString:dir.lastPathComponent] || !got) [files removeItemAtURL:old error:nil];
            arrival = got ? to.path : @"";
        });
    });
    return true;
}

#ifdef BITCHORD_DISCORD
// The linked account, for this phone alone and also while it is locked: the music goes on then.
static NSDictionary *place(void) {
    return @{(__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword, (__bridge id)kSecAttrService: @"com.music.bitchord.blood.discord", (__bridge id)kSecAttrAccount: @"presence"};
}
void bitchord_discord_keep(const char *text) {
    SecItemDelete((__bridge CFDictionaryRef)place());
    if (!text) return;
    NSMutableDictionary *item = [place() mutableCopy];
    item[(__bridge id)kSecValueData] = [@(text) dataUsingEncoding:NSUTF8StringEncoding];
    item[(__bridge id)kSecAttrAccessible] = (__bridge id)kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly;
    OSStatus said = SecItemAdd((__bridge CFDictionaryRef)item, NULL);
    // Then it lasts until the app closes.
    if (said != errSecSuccess) NSLog(@"BitChord: the keychain didn't take Discord's account: %d", (int)said);
}
size_t bitchord_discord_kept(char *out, size_t len) {
    NSMutableDictionary *ask = [place() mutableCopy];
    ask[(__bridge id)kSecReturnData] = @YES;
    CFTypeRef found = NULL;
    if (SecItemCopyMatching((__bridge CFDictionaryRef)ask, &found) != errSecSuccess) return 0;
    NSData *data = CFBridgingRelease(found);
    if (data.length > len) return 0;
    [data getBytes:out length:data.length];
    return data.length;
}

static void discord(uint64_t app) {
    char said[16 << 10];
    int64_t now = (int64_t)([NSDate date].timeIntervalSince1970 * 1000);
    uint64_t n = bitchord_ios_discord(app, bitchord_discord_news(now / 1000), now, (uint8_t *)said, sizeof said - 1);
    said[n] = 0;
    bitchord_discord_hear(said, now / 1000);
}
#endif

@interface BitChordSystem : NSObject
@property(nonatomic, weak) UIWindow *window;
@property(nonatomic) NSTimer *timer;
@property(nonatomic) BOOL away, resume, metered, offline;
// The time iOS gives to finish downloads out of sight, and that it is used up.
@property(nonatomic) UIBackgroundTaskIdentifier grace;
@property(nonatomic) BOOL spent;
@property(nonatomic) NSString *song;
@property(nonatomic) MPMediaItemArtwork *art;
@property(nonatomic) UIImage *cover;
@property(nonatomic) int looks, bits;
// The icon is being changed, and to which it was last.
@property(nonatomic) BOOL dressing;
@property(nonatomic, copy) NSString *worn;
@property(nonatomic) double told, toldAt;
@property(nonatomic) BOOL toldArt;
@end

@implementation BitChordSystem
- (instancetype)initWithWindow:(UIWindow *)window {
    if (!(self = [super init])) return nil;
    _window = window;
    _bits = -1;
    _grace = UIBackgroundTaskInvalid;
    NSNotificationCenter *nc = NSNotificationCenter.defaultCenter;
    [nc addObserver:self selector:@selector(leave) name:UIApplicationWillResignActiveNotification object:nil];
    [nc addObserver:self selector:@selector(back) name:UIApplicationDidBecomeActiveNotification object:nil];
    [nc addObserver:self selector:@selector(interrupted:) name:AVAudioSessionInterruptionNotification object:nil];
    [nc addObserver:self selector:@selector(rerouted:) name:AVAudioSessionRouteChangeNotification object:nil];
    MPRemoteCommandCenter *c = MPRemoteCommandCenter.sharedCommandCenter;
    __weak BitChordSystem *me = self;
    [c.playCommand addTargetWithHandler:^(MPRemoteCommandEvent *e) { (void)e; return [me order:PLAY at:0]; }];
    [c.pauseCommand addTargetWithHandler:^(MPRemoteCommandEvent *e) { (void)e; return [me order:PAUSE at:0]; }];
    [c.togglePlayPauseCommand addTargetWithHandler:^(MPRemoteCommandEvent *e) { (void)e; return [me order:me.bits & 1 ? PAUSE : PLAY at:0]; }];
    [c.nextTrackCommand addTargetWithHandler:^(MPRemoteCommandEvent *e) { (void)e; return [me order:NEXT at:0]; }];
    [c.previousTrackCommand addTargetWithHandler:^(MPRemoteCommandEvent *e) { (void)e; return [me order:BACK at:0]; }];
    [c.changePlaybackPositionCommand addTargetWithHandler:^(MPRemoteCommandEvent *e) {
        return [me order:SEEK at:((MPChangePlaybackPositionCommandEvent *)e).positionTime];
    }];
    static nw_path_monitor_t paths;
    paths = nw_path_monitor_create();
    nw_path_monitor_set_queue(paths, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
    nw_path_monitor_set_update_handler(paths, ^(nw_path_t path) { atomic_store(&expensive, nw_path_is_expensive(path) || nw_path_is_constrained(path)); atomic_store(&gone, nw_path_get_status(path) == nw_path_status_unsatisfied); });
    nw_path_monitor_start(paths);
    bitchord_wrist_open(window, ^(uint32_t order, double value) { [me order:order at:value]; });
    [self every:.5];
    return self;
}

- (void)every:(NSTimeInterval)seconds {
    [_timer invalidate];
    __weak BitChordSystem *me = self;
    _timer = [NSTimer timerWithTimeInterval:seconds repeats:YES block:^(NSTimer *t) { (void)t; [me look]; }];
    [NSRunLoop.mainRunLoop addTimer:_timer forMode:NSRunLoopCommonModes];
}

// Out of sight there are no frames, so this calls the app in their place. iOS lets it for as long as
// something plays.
- (void)leave { _away = YES; [self every:.25]; }
- (void)back { _away = NO; _spent = NO; [self rest]; [self every:.5]; }

// A download, or a backup that is under way, may go on for the half minute or so that iOS allows. While music plays the
// app runs anyway, and the time is kept for when it stops. What isn't done by then waits for the app to be opened.
- (void)finish:(uint64_t)app {
    uint8_t raw[16 << 10];
    bool none = atomic_load(&gone);
    if (none != _offline) { _offline = none; bitchord_ios_work(app, none ? 2 : 3, raw, sizeof raw); }
    BOOL left = _away && !(_bits >= 0 && (_bits & 1)) && bitchord_ios_work(app, 0, raw, sizeof raw) > 0;
    if (!left) { [self rest]; return; }
    if (_spent || _grace != UIBackgroundTaskInvalid) return;
    __weak BitChordSystem *me = self;
    _grace = [UIApplication.sharedApplication beginBackgroundTaskWithName:@"Downloads" expirationHandler:^{ me.spent = YES; [me rest]; }];
}
- (void)rest {
    if (_grace == UIBackgroundTaskInvalid) return;
    UIBackgroundTaskIdentifier was = _grace;
    _grace = UIBackgroundTaskInvalid;
    [UIApplication.sharedApplication endBackgroundTask:was];
}

- (MPRemoteCommandHandlerStatus)order:(uint32_t)order at:(double)seconds {
    uint64_t app = bitchord_app(_window);
    if (!app) return MPRemoteCommandHandlerStatusCommandFailed;
    bitchord_ios_beat(app, order, seconds);
    if (!_away) bitchord_poke(_window);
    [self look];
    return MPRemoteCommandHandlerStatusSuccess;
}

// These two come on other threads.
- (void)interrupted:(NSNotification *)n {
    NSUInteger type = [n.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue];
    NSUInteger options = [n.userInfo[AVAudioSessionInterruptionOptionKey] unsignedIntegerValue];
    dispatch_async(dispatch_get_main_queue(), ^{
        if (type == AVAudioSessionInterruptionTypeBegan) {
            self.resume = (self.bits & 1) == 1 && self.bits >= 0;
            [self order:HUSH at:0];
        } else {
            if (self.resume && (options & AVAudioSessionInterruptionOptionShouldResume)) {
                [AVAudioSession.sharedInstance setActive:YES error:nil];
                [self order:PLAY at:0];
            }
            self.resume = NO;
        }
    });
}
- (void)rerouted:(NSNotification *)n {
    NSUInteger why = [n.userInfo[AVAudioSessionRouteChangeReasonKey] unsignedIntegerValue];
    // Unplugged: the room needn't hear the rest.
    if (why == AVAudioSessionRouteChangeReasonOldDeviceUnavailable) dispatch_async(dispatch_get_main_queue(), ^{ [self order:HUSH at:0]; });
}

/// Gives the home screen the icon that was chosen. The phone tells of it by itself.
- (void)dress:(uint64_t)app {
    UIApplication *phone = UIApplication.sharedApplication;
    if (_dressing || !phone.supportsAlternateIcons) return;
    NSString *now = phone.alternateIconName ?: @"Default";
    uint8_t raw[64];
    uint64_t n = bitchord_ios_icon(app, (const uint8_t *)now.UTF8String, strlen(now.UTF8String), raw, sizeof raw);
    NSString *to = [[NSString alloc] initWithBytes:raw length:n encoding:NSUTF8StringEncoding];
    if (!to.length || [to isEqualToString:now] || [to isEqualToString:_worn]) return;
    _dressing = YES;
    // Asked for once: it may be refused.
    _worn = to;
    [phone setAlternateIconName:[to isEqualToString:@"Default"] ? nil : to completionHandler:^(NSError *error) { (void)error; dispatch_async(dispatch_get_main_queue(), ^{ self.dressing = NO; }); }];
}

- (void)look {
    uint64_t app = bitchord_app(_window);
    if (!app) return;
    if (arrival && bitchord_ios_arrive(app, (const uint8_t *)arrival.UTF8String, strlen(arrival.UTF8String))) { arrival = nil; bitchord_poke(_window); }
    bool metered = atomic_load(&expensive);
    if (metered != _metered) { _metered = metered; bitchord_ios_beat(app, METERED, metered); }
    if (_away) bitchord_ios_beat(app, NONE, 0);
    [self finish:app];
#ifdef BITCHORD_DISCORD
    discord(app);
#endif
    // The clock in black over a white page.
    UIUserInterfaceStyle style = bitchord_ios_bright(app) ? UIUserInterfaceStyleLight : UIUserInterfaceStyleDark;
    if (_window.overrideUserInterfaceStyle != style) _window.overrideUserInterfaceStyle = style;
    // `State.window_bits`.
    uint64_t window = bitchord_ios_window(app);
    UIApplication.sharedApplication.idleTimerDisabled = window & 1;
    if (bitchord_no_clock != ((window & 2) != 0)) { bitchord_no_clock = !bitchord_no_clock; [_window.rootViewController setNeedsStatusBarAppearanceUpdate]; }
    [self dress:app];
    // `Phone.card`: title, artist, position, duration and bits, a line each.
    uint8_t raw[16 << 10];
    uint64_t n = bitchord_ios_card(app, raw, sizeof raw);
    NSString *text = [[NSString alloc] initWithBytes:raw length:n encoding:NSUTF8StringEncoding];
    NSArray<NSString *> *lines = [text componentsSeparatedByString:@"\n"];
    MPNowPlayingInfoCenter *center = MPNowPlayingInfoCenter.defaultCenter;
    if (lines.count != 5) {
        if (_song) center.nowPlayingInfo = nil;
        _song = nil;
        _bits = -1;
        bitchord_wrist_show(nil, nil);
        return;
    }
    double position = lines[2].doubleValue, now = CACurrentMediaTime();
    int bits = lines[4].intValue;
    double speed = bits >> 8 ? (bits >> 8) / 100.0 : 1.0;
    BOOL live = (bits & 4) != 0, runs = (bits & 1) && !(bits & 2);
    NSString *song = [@[lines[0], lines[1], lines[3]] componentsJoinedByString:@"\n"];
    BOOL same = [song isEqualToString:_song];
    if (!same) { _song = song; _art = nil; _looks = 0; }
    // From the network it takes a moment, and some songs have none.
    if (!_art && _looks < 40) { _looks++; _art = [self cover:app]; }
    bitchord_wrist_show(text, _art ? _cover : nil);
    double expected = _told + (runs ? (now - _toldAt) * speed : 0);
    // The system counts on by itself, so it is told of a change and not of every second.
    if (same && bits == _bits && _toldArt == (_art != nil) && (live || fabs(position - expected) < 1.5)) return;
    _bits = bits;
    _told = position;
    _toldAt = now;
    _toldArt = _art != nil;
    NSMutableDictionary *info = [@{
        MPMediaItemPropertyTitle: lines[0], MPMediaItemPropertyArtist: lines[1],
        MPNowPlayingInfoPropertyPlaybackRate: @(runs ? speed : 0.0), MPNowPlayingInfoPropertyIsLiveStream: @(live),
    } mutableCopy];
    if (!live) {
        info[MPMediaItemPropertyPlaybackDuration] = @(lines[3].doubleValue);
        info[MPNowPlayingInfoPropertyElapsedPlaybackTime] = @(position);
    }
    if (_art) info[MPMediaItemPropertyArtwork] = _art;
    center.nowPlayingInfo = info;
    MPRemoteCommandCenter.sharedCommandCenter.changePlaybackPositionCommand.enabled = !live;
}

- (MPMediaItemArtwork *)cover:(uint64_t)app {
    NSMutableData *data = [NSMutableData dataWithLength:8 << 20];
    data.length = bitchord_ios_picture(app, data.mutableBytes, data.length);
    UIImage *image = data.length ? [UIImage imageWithData:data] : nil;
    _cover = image;
    return image ? [[MPMediaItemArtwork alloc] initWithBoundsSize:image.size requestHandler:^(CGSize size) { (void)size; return image; }] : nil;
}
@end

static BitChordSystem *system_;
void bitchord_watch(UIWindow *window) { system_ = [[BitChordSystem alloc] initWithWindow:window]; }

// Google's own sign-in page. The password goes to Google and is never seen here. What is taken is
// YouTube Music's cookie, and only when the button is pressed, since an account with several channels
// still has one to choose. It is left in a file for the app, app/account.blood.
@interface BitChordLogin : UIViewController <WKNavigationDelegate>
@property(nonatomic) WKWebView *web;
@property(nonatomic) BOOL left;
@end

@implementation BitChordLogin
- (void)viewDidLoad {
    [super viewDidLoad];
    self.title = @"YouTube Music";
    WKWebViewConfiguration *config = [WKWebViewConfiguration new];
    // Nobody is signed in here from last time, and nothing stays afterwards.
    config.websiteDataStore = WKWebsiteDataStore.nonPersistentDataStore;
    _web = [[WKWebView alloc] initWithFrame:self.view.bounds configuration:config];
    _web.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _web.navigationDelegate = self;
    [self.view addSubview:_web];
    self.navigationItem.leftBarButtonItem = [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemCancel target:self action:@selector(cancel)];
    self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"Use this account" style:UIBarButtonItemStyleDone target:self action:@selector(take)];
    self.navigationItem.rightBarButtonItem.enabled = NO;
    NSString *start = @"https://accounts.google.com/ServiceLogin?ltmpl=music&service=youtube&prompt=select_account&continue=https%3A%2F%2Fmusic.youtube.com%2F";
    [_web loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:start]]];
}

- (BOOL)there { return [_web.URL.scheme isEqualToString:@"https"] && [_web.URL.host isEqualToString:@"music.youtube.com"]; }
- (void)webView:(WKWebView *)web didFinishNavigation:(WKNavigation *)navigation {
    (void)web; (void)navigation;
    self.navigationItem.rightBarButtonItem.enabled = self.there;
}

- (void)take {
    if (!self.there) return;
    NSString *probe = @"(function(){try{var g=function(k){var v=window.ytcfg.get(k);return v==null?'':String(v)};"
        "return window.ytcfg.get('LOGGED_IN')?[g('DELEGATED_SESSION_ID'),g('DATASYNC_ID'),g('SESSION_INDEX'),g('VISITOR_DATA')]:null}catch(e){return null}})()";
    [_web evaluateJavaScript:probe completionHandler:^(id answer, NSError *error) {
        (void)error;
        if (![answer isKindOfClass:NSArray.class] || [answer count] != 4) return;
        [self.web.configuration.websiteDataStore.httpCookieStore getAllCookies:^(NSArray<NSHTTPCookie *> *all) {
            // Those a browser would send to https://music.youtube.com/.
            NSMutableArray<NSString *> *cookies = [NSMutableArray new];
            for (NSHTTPCookie *c in all) {
                BOOL ours = [c.domain isEqualToString:@".youtube.com"] || [c.domain isEqualToString:@"music.youtube.com"] || [c.domain isEqualToString:@".music.youtube.com"];
                if (ours && [c.path isEqualToString:@"/"]) [cookies addObject:[NSString stringWithFormat:@"%@=%@", c.name, c.value]];
            }
            NSString *page = answer[0], *user = page.length ? page : answer[1];
            [self leave:[@[[cookies componentsJoinedByString:@"; "], page, user, answer[2], answer[3]] componentsJoinedByString:@"\n"]];
            [self dismissViewControllerAnimated:YES completion:nil];
        }];
    }];
}
- (void)cancel { [self dismissViewControllerAnimated:YES completion:nil]; }

- (void)leave:(NSString *)text {
    _left = YES;
    NSString *path = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/sign-in"];
    [NSFileManager.defaultManager createDirectoryAtPath:path.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
    // Whole or not at all: the app may be looking.
    [[text dataUsingEncoding:NSUTF8StringEncoding] writeToFile:path options:NSDataWritingAtomic | NSDataWritingFileProtectionComplete error:nil];
}
- (void)viewDidDisappear:(BOOL)animated {
    [super viewDidDisappear:animated];
    // An empty file says that nothing came of it.
    if (!_left) [self leave:@""];
    if (system_.window) bitchord_poke(system_.window);
}
@end

bool bitchord_sign_in(void) {
    UIViewController *root = system_.window.rootViewController;
    if (!root || root.presentedViewController) return false;
    UINavigationController *page = [[UINavigationController alloc] initWithRootViewController:[BitChordLogin new]];
    // Not while the app is in the middle of the event that asked for it.
    dispatch_async(dispatch_get_main_queue(), ^{ [root presentViewController:page animated:YES completion:nil]; });
    return true;
}
