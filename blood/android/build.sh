#!/bin/sh
# Builds bitchord.apk, signed with a debug key it makes on first use.
# Needs ANDROID_NDK_HOME (r27 or newer), and ANDROID_HOME with build-tools and a platform (35), and a JDK (17 or newer).
set -eu
cd "$(dirname "$0")/.."
: "${ANDROID_NDK_HOME:?set it to an Android NDK}" "${ANDROID_HOME:?set it to an Android SDK}"
tools=$(ls -d "$ANDROID_HOME"/build-tools/* | sort -V | tail -1)
platform=$(ls -d "$ANDROID_HOME"/platforms/android-* | sort -V | tail -1)
out=${1:-target/android}
mkdir -p "$out/lib/arm64-v8a" "$out/res/mipmap-xxxhdpi" "$out/res/drawable-xhdpi" "$out/assets/fonts"

blood build bitchord.android --emit cdylib --target android-arm64 -o "$out/lib/arm64-v8a/libapp.so"

# The little Java there is: java/, for what only Java can be.
rm -rf "$out/classes"
mkdir -p "$out/classes"
javac -nowarn -source 17 -target 17 -classpath "$platform/android.jar" -d "$out/classes" android/java/com/music/bitchord/blood/*.java
"$tools/d8" --release --min-api 28 --lib "$platform/android.jar" --output "$out" "$out"/classes/com/music/bitchord/blood/*.class

# The Kotlin app's own icon and typefaces, so there is one copy of each.
for cut in regular medium semibold bold; do cp "../app/src/main/res/font/sf_pro_display_$cut.otf" "$out/assets/fonts/"; done
cp ../app/src/main/res/mipmap-xxxhdpi/ic_launcher.webp "$out/res/mipmap-xxxhdpi/"
cp ../tv/src/main/res/drawable-xhdpi/tv_banner.png "$out/res/drawable-xhdpi/"
"$tools/aapt2" compile --dir "$out/res" -o "$out/res.zip"
"$tools/aapt2" link -I "$platform/android.jar" --manifest android/AndroidManifest.xml -A "$out/assets" -o "$out/unaligned.apk" "$out/res.zip"
# Stored, not compressed, and on a 16 KB boundary: Android maps the library straight from the APK.
(cd "$out" && zip -q -0 unaligned.apk lib/arm64-v8a/libapp.so && zip -q unaligned.apk classes.dex)
"$tools/zipalign" -f -P 16 4 "$out/unaligned.apk" "$out/bitchord.apk"

key=${BITCHORD_KEYSTORE:-$out/debug.keystore}
[ -f "$key" ] || keytool -genkeypair -keystore "$key" -storepass android -keypass android -alias debug \
    -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Debug" 2>/dev/null
"$tools/apksigner" sign --ks "$key" --ks-pass "pass:${BITCHORD_KEYSTORE_PASS:-android}" "$out/bitchord.apk"
echo "$out/bitchord.apk"
