#!/bin/sh
# Builds the watch app, ../wearos, for this port: bitchord-watch.apk. Run it after build.sh, whose key it signs with:
# a watch and a phone only hear each other when their apps have the same name and key.
# It also puts it into bitchord.apk, which can then bring the one on a watch up to date.
# Needs ANDROID_HOME with build-tools and platform 36, and a JDK (17 or newer).
set -eu
cd "$(dirname "$0")/.."
: "${ANDROID_HOME:?set it to an Android SDK}"
tools=$(ls -d "$ANDROID_HOME"/build-tools/* | sort -V | tail -1)
out=${1:-target/android}
key=${BITCHORD_KEYSTORE:-$out/debug.keystore}
[ -f "$key" ] || { echo "no $key yet: run android/build.sh first" >&2; exit 1; }
(cd .. && ${GRADLE:-./gradlew} :wearos:assembleBloodDebug)
cp ../wearos/build/outputs/apk/blood/debug/*.apk "$out/bitchord-watch.apk"
"$tools/apksigner" sign --ks "$key" --ks-pass "pass:${BITCHORD_KEYSTORE_PASS:-android}" "$out/bitchord-watch.apk"

within=$out/with-watch/assets/wear
mkdir -p "$within"
cp "$out/bitchord-watch.apk" "$within/BitChordWear.apk"
if command -v sha256sum > /dev/null; then sha256sum "$within/BitChordWear.apk"; else shasum -a 256 "$within/BitChordWear.apk"; fi | cut -d ' ' -f 1 > "$within/BitChordWear.sha256"
cp "$out/unaligned.apk" "$out/with-watch/unaligned.apk"
(cd "$out/with-watch" && zip -q unaligned.apk assets/wear/BitChordWear.apk assets/wear/BitChordWear.sha256)
"$tools/zipalign" -f -P 16 4 "$out/with-watch/unaligned.apk" "$out/bitchord.apk"
"$tools/apksigner" sign --ks "$key" --ks-pass "pass:${BITCHORD_KEYSTORE_PASS:-android}" "$out/bitchord.apk"
echo "$out/bitchord-watch.apk"
echo "$out/bitchord.apk"
