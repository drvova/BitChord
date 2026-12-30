#!/bin/sh
# Builds BitChord.app on a Mac with Xcode: `ios/build.sh sim` (the default) or `ios/build.sh device`. With `watch` after that,
# the Apple Watch app, from watchos/, is in it.
# BLOOD_SRC is a checkout of Blood at the tag workspace.blood names; the UIKit and Metal host is there.
# A device build is signed when CODESIGN_IDENTITY and PROVISIONING_PROFILE are set. The profile must
# cover com.music.bitchord.blood, or BUNDLE_ID if that is set, and WATCH_PROVISIONING_PROFILE the same with .watchkitapp after it.
# ONNXRUNTIME_XCFRAMEWORK, when set, is its folder from the makers' NuGet package (Microsoft.ML.OnnxRuntime 1.28.0,
# runtimes/ios/native): Automix's models then go in as well. Without it Automix mixes by what the app measures itself.
# DISCORD_SOCIAL_SDK, the unpacked C++ SDK from Discord's developer portal, puts the song in Discord. DISCORD_APP_ID is then the application
# there that people link their account to: README.md says how to set it up.
set -eu
cd "$(dirname "$0")/.."
: "${BLOOD_SRC:?set it to a checkout of github.com/anomalyco/blood}"
case ${1:-sim} in
    sim) sdk=iphonesimulator target=ios-sim-arm64 triple=arm64-apple-ios17.4-simulator watch_sdk=watchsimulator watch_triple=arm64-apple-watchos10.0-simulator ;;
    # The arm64_32 of every watch with watchOS 10.
    device) sdk=iphoneos target=ios-arm64 triple=arm64-apple-ios17.4 watch_sdk=watchos watch_triple=arm64_32-apple-watchos10.0 ;;
    *) echo "usage: ios/build.sh [sim|device] [watch]" >&2; exit 2 ;;
esac
case ${2:-} in
    "") ;;
    watch)
        # Before the long part, not after it.
        xcrun --sdk "$watch_sdk" --show-sdk-path >/dev/null || { echo "Xcode has no $watch_sdk SDK: add watchOS in its settings, under Components" >&2; exit 1; }
        if [ "$sdk" = iphoneos ] && [ -n "${CODESIGN_IDENTITY:-}" ] && [ -n "${PROVISIONING_PROFILE:-}" ]; then : "${WATCH_PROVISIONING_PROFILE:?the watch app needs a profile of its own}"; fi ;;
    *) echo "usage: ios/build.sh [sim|device] [watch]" >&2; exit 2 ;;
esac
id=${BUNDLE_ID:-com.music.bitchord.blood}
out=target/$target
app=$out/BitChord.app
# A watch app of an earlier build isn't to stay in one without.
rm -rf "$app/Watch"
mkdir -p "$app/fonts"

# Signs an app, $1, whose bundle ID is $2, with the profile $3. What is inside another app has to be signed before that is.
sign() {
    if [ "$sdk" = iphonesimulator ]; then
        codesign --force --sign - "$1"
    elif [ -n "${CODESIGN_IDENTITY:-}" ] && [ -n "$3" ]; then
        cp "$3" "$1/embedded.mobileprovision"
        security cms -D -i "$3" >"$out/profile.plist"
        plutil -extract Entitlements xml1 -o "$out/entitlements.plist" "$out/profile.plist"
        # A profile for all of a team's apps says "*" here, and an app has to say which one it is.
        prefix=$(plutil -extract ApplicationIdentifierPrefix.0 raw -o - "$out/profile.plist")
        plutil -replace application-identifier -string "$prefix.$2" "$out/entitlements.plist"
        codesign --force --sign "$CODESIGN_IDENTITY" --entitlements "$out/entitlements.plist" "$1"
    fi
}

blood build bitchord.ios --emit staticlib --target "$target" --emit-header "$out/BloodApp.h" -o "$out/libbitchord.a"
hears=
if [ -n "${ONNXRUNTIME_XCFRAMEWORK:-}" ]; then
    # A library that is linked in, not one to load: an app may not bring its own any other way without signing each.
    if [ "$sdk" = iphonesimulator ]; then slice=$(ls -d "$ONNXRUNTIME_XCFRAMEWORK"/ios-*simulator); else slice=$ONNXRUNTIME_XCFRAMEWORK/ios-arm64; fi
    hears="-DBITCHORD_ONNXRUNTIME_LINKED -F $slice -framework onnxruntime -framework CoreML -framework Accelerate -lc++"
    mkdir -p "$app/models"
    cp ../app/src/main/assets/beat_this_final0_q8.onnx ../app/src/main/assets/vocals_umxhq_int8.onnx "$app/models/"
fi
# Discord's SDK isn't ours to pass on, so it is only in a build that was given one.
discord=
rm -rf "$app/Frameworks" "$app/License-Notices.txt"
if [ -n "${DISCORD_SOCIAL_SDK:-}" ]; then
    case ${DISCORD_APP_ID:?the number of your application in the developer portal of Discord} in *[!0-9]*) echo "DISCORD_APP_ID is a number" >&2; exit 1 ;; esac
    kit=$(find "$DISCORD_SOCIAL_SDK" -type d -name discord_partner_sdk.xcframework | sort -r | head -1) # release before debug
    [ -n "$kit" ] || { echo "no discord_partner_sdk.xcframework in $DISCORD_SOCIAL_SDK" >&2; exit 1; }
    if [ "$sdk" = iphonesimulator ]; then slice=$(find "$kit" -maxdepth 1 -name 'ios-*simulator' | head -1); else slice=$kit/ios-arm64; fi
    [ -d "$slice/discord_partner_sdk.framework" ] || { echo "$kit has nothing for $target" >&2; exit 1; }
    xcrun --sdk "$sdk" clang++ -target "$triple" -std=c++20 -O2 -Wall -Wextra -DBITCHORD_DISCORD_APP="${DISCORD_APP_ID}ull" -F "$slice" -c ios/discord.cpp -o "$out/discord.o"
    discord="-DBITCHORD_DISCORD $out/discord.o -F $slice -framework discord_partner_sdk -lc++ -Wl,-rpath,@executable_path/Frameworks"
    mkdir -p "$app/Frameworks"
    cp -R "$slice/discord_partner_sdk.framework" "$app/Frameworks/"
    # Discord wants these passed on with it.
    notices=$(find "$DISCORD_SOCIAL_SDK" -name License-Notices.txt | head -1)
    [ -z "$notices" ] || cp "$notices" "$app/"
fi
xcrun --sdk "$sdk" clang -target "$triple" -std=gnu23 -fobjc-arc -O2 \
    -I "$out" -I "$BLOOD_SRC/pkg/ui" -I "$BLOOD_SRC/pkg/ui/ios" -I "$BLOOD_SRC/pkg/ui/mac" \
    -I audio/vendor/opus/include -I audio/vendor/opus/celt -I audio/vendor/opus/silk \
    -I audio/vendor/opus/silk/float -I audio/vendor/opus/src -I audio/vendor/opus \
    -I audio/vendor/faad/include -I audio/vendor/faad/libfaad \
    ios/main.m ios/system.m ios/player.m ios/opus.m ios/faad.m ios/dolby.m ios/film.m ios/buzz.m ios/lean.m ios/net.m ios/wire.m ios/apple_watch.m ios/host.m "$BLOOD_SRC/pkg/ui/mac/metal_mac.m" \
    "$out/libbitchord.a" \
    -framework UIKit -framework Metal -framework QuartzCore -framework CoreText -framework CoreGraphics \
    -framework ImageIO -framework UniformTypeIdentifiers -framework CoreVideo -framework CoreMedia -framework IOSurface \
    -framework AVFoundation -framework MediaPlayer -framework CoreMotion -framework WatchConnectivity -framework WebKit -framework Network -framework AudioToolbox -framework CoreFoundation -framework Security $hears $discord \
    -o "$app/BitChord"
cp ios/Info.plist "$app/"
plutil -replace CFBundleIdentifier -string "$id" "$app/Info.plist"
if [ -n "$discord" ]; then
    # The way back from Discord's page, and leave to see whether its app is there.
    plutil -insert CFBundleURLTypes.1 -json "{\"CFBundleURLSchemes\":[\"discord-$DISCORD_APP_ID\"]}" "$app/Info.plist"
    plutil -insert LSApplicationQueriesSchemes -json '["discord"]' "$app/Info.plist"
fi
for cut in regular medium semibold bold heavy; do cp "../app/src/main/res/font/sf_pro_display_$cut.otf" "$app/fonts/"; done
cp ios/icons/*.png "$app/"
# The Mac's own trusted certificates, for YouTube Music: Blood's TLS can't read the phone's.
cp "${BITCHORD_ROOTS:-/etc/ssl/cert.pem}" "$app/cert.pem"

if [ "${2:-}" = watch ]; then
    watch="$app/Watch/BitChordWatch.app"
    mkdir -p "$watch"
    xcrun --sdk "$watch_sdk" swiftc -target "$watch_triple" -swift-version 5 -O -parse-as-library -module-name BitChordWatch \
        watchos/model/*.swift watchos/ui/*.swift -o "$watch/BitChordWatch"
    cp watchos/Info.plist "$watch/"
    plutil -replace CFBundleIdentifier -string "$id.watchkitapp" "$watch/Info.plist"
    plutil -replace WKCompanionAppBundleIdentifier -string "$id" "$watch/Info.plist"
    for key in CFBundleShortVersionString CFBundleVersion; do
        plutil -replace "$key" -string "$(plutil -extract "$key" raw -o - "$app/Info.plist")" "$watch/Info.plist"
    done
    # The icon is the Android app's. Xcode's tool for it wants the watchOS simulator, and without that the app has a blank one.
    icon=$out/watch.xcassets/AppIcon.appiconset
    mkdir -p "$icon"
    sips -z 1024 1024 ../app/src/main/ic_launcher-playstore.png --out "$icon/icon.png" >/dev/null
    echo '{"images":[{"filename":"icon.png","idiom":"universal","platform":"watchos","size":"1024x1024"}],"info":{"author":"xcode","version":1}}' >"$icon/Contents.json"
    if xcrun actool "$out/watch.xcassets" --compile "$watch" --platform "$watch_sdk" --minimum-deployment-target 10.0 --target-device watch \
        --app-icon AppIcon --output-partial-info-plist "$out/icon.plist" >"$out/icon.log" 2>&1; then
        /usr/libexec/PlistBuddy -c "Merge $out/icon.plist" "$watch/Info.plist"
        plutil -replace CFBundleIconName -string AppIcon "$watch/Info.plist"
    else
        echo "the watch app goes without its icon: see $out/icon.log" >&2
    fi
    sign "$watch" "$id.watchkitapp" "${WATCH_PROVISIONING_PROFILE:-}"
fi
if [ -n "$discord" ]; then
    if [ "$sdk" = iphonesimulator ]; then codesign --force --sign - "$app/Frameworks/discord_partner_sdk.framework"
    elif [ -n "${CODESIGN_IDENTITY:-}" ]; then codesign --force --sign "$CODESIGN_IDENTITY" "$app/Frameworks/discord_partner_sdk.framework"; fi
fi
sign "$app" "$id" "${PROVISIONING_PROFILE:-}"
echo "$app"
