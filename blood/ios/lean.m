// Which way is up for the iPhone, for audio/lean.c. Asking for this much needs nobody's leave.
#import <CoreMotion/CoreMotion.h>

bool bc_audio_lean(bool on, float *out, size_t n) {
    static CMMotionManager *all;
    if (n < 2 || (!all && !on)) return false;
    if (!all) { all = [CMMotionManager new]; all.deviceMotionUpdateInterval = 1.0 / 50.0; }
    if (!all.deviceMotionAvailable) return false;
    if (on != all.deviceMotionActive) { if (on) [all startDeviceMotionUpdates]; else [all stopDeviceMotionUpdates]; }
    CMDeviceMotion *now = on ? all.deviceMotion : nil;
    if (!now) return false;
    // Apple says where down is.
    out[0] = (float)-now.gravity.x;
    out[1] = (float)-now.gravity.y;
    return true;
}
