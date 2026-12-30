// The iPhone's motor, for audio/buzz.c. iOS leaves it still where the listener switched the system's own feedback off.
#import <UIKit/UIKit.h>

// `how` is a `bitchord.app.Feel`.
void bc_audio_buzz(uint32_t how) {
    dispatch_async(dispatch_get_main_queue(), ^{
        if (how == 1) { [[UISelectionFeedbackGenerator new] selectionChanged]; return; }
        UIImpactFeedbackStyle style = how == 3 || how == 9 ? UIImpactFeedbackStyleLight : how == 2 || how == 6 || how == 7 ? UIImpactFeedbackStyleMedium : UIImpactFeedbackStyleRigid;
        [[[UIImpactFeedbackGenerator alloc] initWithStyle:style] impactOccurred];
    });
}
