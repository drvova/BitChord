#!/bin/sh
# Builds BitChord.app on a Mac with Xcode: `ios/build.sh sim` (the default) or `ios/build.sh device`.
# BLOOD_SRC is a checkout of Blood at the tag workspace.blood names; the UIKit and Metal host is there.
# A device build is signed when CODESIGN_IDENTITY and PROVISIONING_PROFILE are set. The profile must
# cover com.music.bitchord.blood.
# ONNXRUNTIME_XCFRAMEWORK, when set, is its folder from the makers' NuGet package (Microsoft.ML.OnnxRuntime 1.28.0,
# runtimes/ios/native): Automix's models then go in as well. Without it Automix mixes by what the app measures itself.
set -eu
cd "$(dirname "$0")/.."
: "${BLOOD_SRC:?set it to a checkout of github.com/anomalyco/blood}"
case ${1:-sim} in
    sim) sdk=iphonesimulator target=ios-sim-arm64 triple=arm64-apple-ios17.4-simulator ;;
    device) sdk=iphoneos target=ios-arm64 triple=arm64-apple-ios17.4 ;;
    *) echo "usage: ios/build.sh [sim|device]" >&2; exit 2 ;;
esac
out=target/$target
app=$out/BitChord.app
mkdir -p "$app/fonts"

blood build bitchord.ios --emit staticlib --target "$target" --emit-header "$out/BloodApp.h" -o "$out/libbitchord.a"
hears=
if [ -n "${ONNXRUNTIME_XCFRAMEWORK:-}" ]; then
    # A library that is linked in, not one to load: an app may not bring its own any other way without signing each.
    if [ "$sdk" = iphonesimulator ]; then slice=$(ls -d "$ONNXRUNTIME_XCFRAMEWORK"/ios-*simulator); else slice=$ONNXRUNTIME_XCFRAMEWORK/ios-arm64; fi
    hears="-DBITCHORD_ONNXRUNTIME_LINKED -F $slice -framework onnxruntime -framework CoreML -framework Accelerate -lc++"
    mkdir -p "$app/models"
    cp ../app/src/main/assets/beat_this_final0_q8.onnx ../app/src/main/assets/vocals_umxhq_int8.onnx "$app/models/"
fi
xcrun --sdk "$sdk" clang -target "$triple" -std=gnu23 -fobjc-arc -O2 \
    -I "$out" -I "$BLOOD_SRC/pkg/ui" -I "$BLOOD_SRC/pkg/ui/ios" -I "$BLOOD_SRC/pkg/ui/mac" \
    -I audio/vendor/opus/include -I audio/vendor/opus/celt -I audio/vendor/opus/silk \
    -I audio/vendor/opus/silk/float -I audio/vendor/opus/src -I audio/vendor/opus \
    -I audio/vendor/faad/include -I audio/vendor/faad/libfaad \
    ios/main.m ios/system.m ios/player.m ios/opus.m ios/faad.m ios/film.m ios/net.m ios/host.m "$BLOOD_SRC/pkg/ui/mac/metal_mac.m" \
    "$out/libbitchord.a" \
    -framework UIKit -framework Metal -framework QuartzCore -framework CoreText -framework CoreGraphics \
    -framework ImageIO -framework UniformTypeIdentifiers -framework CoreVideo -framework CoreMedia -framework IOSurface \
    -framework AVFoundation -framework MediaPlayer -framework WebKit -framework Network -framework AudioToolbox -framework CoreFoundation -framework Security $hears \
    -o "$app/BitChord"
cp ios/Info.plist "$app/"
for cut in regular medium semibold bold; do cp "../app/src/main/res/font/sf_pro_display_$cut.otf" "$app/fonts/"; done
# The Mac's own trusted certificates, for YouTube Music: Blood's TLS can't read the phone's.
cp "${BITCHORD_ROOTS:-/etc/ssl/cert.pem}" "$app/cert.pem"

if [ "$sdk" = iphonesimulator ]; then
    codesign --force --sign - "$app"
elif [ -n "${CODESIGN_IDENTITY:-}" ] && [ -n "${PROVISIONING_PROFILE:-}" ]; then
    cp "$PROVISIONING_PROFILE" "$app/embedded.mobileprovision"
    security cms -D -i "$PROVISIONING_PROFILE" >"$out/profile.plist"
    plutil -extract Entitlements xml1 -o "$out/entitlements.plist" "$out/profile.plist"
    codesign --force --sign "$CODESIGN_IDENTITY" --entitlements "$out/entitlements.plist" "$app"
fi
echo "$app"
