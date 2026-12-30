#!/bin/sh
# Builds bitchord.apk, signed with a debug key it makes on first use.
# Needs ANDROID_NDK_HOME (r27 or newer), and ANDROID_HOME with build-tools and a platform (35), and a JDK (17 or newer).
# On first use it also fetches the libraries that reach a watch: libraries.txt.
# DISCORD_SOCIAL_SDK, the unpacked C++ SDK from Discord's developer portal, 1.10 or newer, puts the song in Discord.
set -eu
cd "$(dirname "$0")/.."
: "${ANDROID_NDK_HOME:?set it to an Android NDK}" "${ANDROID_HOME:?set it to an Android SDK}"
tools=$(ls -d "$ANDROID_HOME"/build-tools/* | sort -V | tail -1)
platform=$(ls -d "$ANDROID_HOME"/platforms/android-* | sort -V | tail -1)
out=${1:-target/android}
mkdir -p "$out/lib/arm64-v8a" "$out/res/values" "$out/res/font" "$out/assets/fonts"

blood build bitchord.android --emit cdylib --target android-arm64 -o "$out/lib/arm64-v8a/libapp.so"

cp assets/fonts/*.otf "$out/assets/fonts/"
# The icons to choose from, the widgets, the car's pictures and the television's banner.
cp -R android/res/. "$out/res/"
cp assets/fonts/sf_pro_display_semibold.otf "$out/res/font/"

# Automix's models, and what runs them: a cut of ONNX Runtime (../native/onnxruntime).
mkdir -p "$out/assets/models"
cp assets/models/*.onnx "$out/assets/models/"
unzip -p assets/onnxruntime-android-1.28.0-automix.aar jni/arm64-v8a/libonnxruntime.so > "$out/lib/arm64-v8a/libonnxruntime.so"

# Each library is checked against its sum, and opened up in a folder of its own.
libraries=$out/libraries
mkdir -p "$libraries"
jars= rules= tables=
# A Mac may have a sha256sum of its own, which goes by other rules.
intact() { if [ "$(uname -s)" != Darwin ]; then sha256sum -c --status; else shasum -a 256 -c --status; fi 2> /dev/null; }
while read -r sum path; do
    file=$libraries/${path##*/}
    if ! echo "$sum  $file" | intact; then
        curl -fsSL --retry 3 -o "$file" "https://dl.google.com/android/maven2/$path"
        echo "$sum  $file" | intact || { echo "$path is not the file it was" >&2; exit 1; }
    fi
    case $file in
    *.jar) jars="$jars $file" ;;
    *)
        dir=${file%.aar}
        mkdir -p "$dir"
        unzip -qo "$file" -d "$dir"
        jars="$jars $dir/classes.jar"
        [ ! -s "$dir/proguard.txt" ] || rules="$rules --pg-conf $dir/proguard.txt"
        # Only what Play services itself looks up: a message for a phone where they are missing.
        case $file in *play-services*)
            if [ -d "$dir/res" ]; then "$tools/aapt2" compile --dir "$dir/res" -o "$dir/res.zip"; tables="$tables $dir/res.zip"; fi ;;
        esac ;;
    esac
done < android/libraries.txt

# Discord's SDK isn't ours to pass on, so it is only in a build that was given one.
libs="lib/arm64-v8a/libapp.so lib/arm64-v8a/libonnxruntime.so"
rm -rf "$out/discord" "$out/assets/discord" "$out"/lib/arm64-v8a/libpresence.so "$out"/lib/arm64-v8a/libdiscord_partner_sdk.so "$out"/lib/arm64-v8a/libc++_shared.so
if [ -n "${DISCORD_SOCIAL_SDK:-}" ]; then
    aar=$(find "$DISCORD_SOCIAL_SDK" -name discord_partner_sdk.aar -path '*release*' | head -1)
    [ -n "$aar" ] || { echo "no release/discord_partner_sdk.aar in $DISCORD_SOCIAL_SDK" >&2; exit 1; }
    mkdir -p "$out/discord"
    unzip -qo "$aar" -d "$out/discord"
    header=$(find "$out/discord" "$DISCORD_SOCIAL_SDK" -name discordpp.h | head -1)
    [ -n "$header" ] && [ -f "$out/discord/jni/arm64-v8a/libdiscord_partner_sdk.so" ] || { echo "$aar has no header or no library for 64-bit ARM" >&2; exit 1; }
    cp "$out/discord/jni/arm64-v8a/libdiscord_partner_sdk.so" "$out/lib/arm64-v8a/"
    ndk=$(ls -d "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/* | head -1)
    "$ndk/bin/clang++" --target=aarch64-linux-android28 -std=c++20 -O2 -Wall -Wextra -fPIC -shared -static-libstdc++ \
        -Wl,-z,max-page-size=16384 -Wl,--no-undefined -isystem "$(dirname "$header")" android/presence.cpp \
        -L"$out/lib/arm64-v8a" -ldiscord_partner_sdk -o "$out/lib/arm64-v8a/libpresence.so"
    libs="$libs lib/arm64-v8a/libpresence.so lib/arm64-v8a/libdiscord_partner_sdk.so"
    if "$ndk/bin/llvm-readelf" -d "$out/lib/arm64-v8a/libdiscord_partner_sdk.so" | grep -q 'libc++_shared'; then
        cp "$ndk/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so" "$out/lib/arm64-v8a/"
        libs="$libs lib/arm64-v8a/libc++_shared.so"
    fi
    jars="$jars $out/discord/classes.jar"
    [ ! -s "$out/discord/proguard.txt" ] || rules="$rules --pg-conf $out/discord/proguard.txt"
    # Discord wants these passed on with it.
    notices=$(find "$DISCORD_SOCIAL_SDK" -name 'License-Notices.txt' | head -1)
    if [ -n "$notices" ]; then mkdir -p "$out/assets/discord"; cp "$notices" "$out/assets/discord/"; fi
fi

cp android/watch.xml android/widget.xml "$out/res/values/"
"$tools/aapt2" compile --dir "$out/res" -o "$out/res.zip"
rm -rf "$out/gen" "$out/classes"
mkdir -p "$out/gen" "$out/classes"
"$tools/aapt2" link -I "$platform/android.jar" --manifest android/AndroidManifest.xml -A "$out/assets" -0 .onnx \
    --auto-add-overlay --java "$out/gen" --extra-packages com.google.android.gms.base:com.google.android.gms.common \
    -o "$out/unaligned.apk" $tables "$out/res.zip"

# The little Java there is: java/, for what only Java can be. Of the libraries only what it uses goes in.
javac -nowarn -source 17 -target 17 -classpath "$platform/android.jar$(printf ':%s' $jars)" -d "$out/classes" \
    android/java/com/music/bitchord/blood/*.java $(find "$out/gen" -name '*.java')
java -cp "$tools/lib/d8.jar" com.android.tools.r8.R8 --release --min-api 28 --lib "$platform/android.jar" \
    --pg-conf android/rules.pro $rules --output "$out" $(find "$out/classes" -name '*.class') $jars
# Stored, not compressed, and on a 16 KB boundary: Android maps the libraries straight from the APK.
(cd "$out" && zip -q -0 unaligned.apk $libs && zip -q unaligned.apk classes.dex)
"$tools/zipalign" -f -P 16 4 "$out/unaligned.apk" "$out/bitchord.apk"

key=${BITCHORD_KEYSTORE:-$out/debug.keystore}
[ -f "$key" ] || keytool -genkeypair -keystore "$key" -storepass android -keypass android -alias debug \
    -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Debug" 2>/dev/null
"$tools/apksigner" sign --ks "$key" --ks-pass "pass:${BITCHORD_KEYSTORE_PASS:-android}" "$out/bitchord.apk"
echo "$out/bitchord.apk"
