#!/bin/sh
# Makes what a person opens out of what build.sh built, on the system it is for:  pack.sh FOLDER OUT
# On a Mac OUT gets BitChord.app, and on Windows and Linux a folder BitChord. Neither is signed by a known developer.
set -eu
cd "$(dirname "$0")/.."
from=$1 out=$2
rm -rf "$out/BitChord" "$out/BitChord.app"
mkdir -p "$out"
case "$(uname -s)" in
Darwin)
    app=$out/BitChord.app/Contents
    mkdir -p "$app/MacOS" "$app/Resources"
    cp -R "$from/." "$app/Resources/"
    mv "$app/Resources/bitchord" "$app/MacOS/bitchord"
    set=$out/icon.iconset
    mkdir -p "$set"
    for n in 16 32 128 256; do
        sips -z $n $n assets/icon.png --out "$set/icon_${n}x$n.png" > /dev/null
        sips -z $((n * 2)) $((n * 2)) assets/icon.png --out "$set/icon_${n}x$n@2x.png" > /dev/null
    done
    iconutil -c icns "$set" -o "$app/Resources/icon.icns"
    rm -r "$set"
    least=$(otool -l "$app/MacOS/bitchord" | awk '$1 == "minos" { print $2; exit }')
    cat > "$app/Info.plist" <<P
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleExecutable</key><string>bitchord</string>
    <key>CFBundleIconFile</key><string>icon</string>
    <key>CFBundleIdentifier</key><string>com.music.bitchord.blood</string>
    <key>CFBundleName</key><string>BitChord</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>${BITCHORD_VERSION:-0.1}</string>
    <key>CFBundleVersion</key><string>${BITCHORD_VERSION:-0.1}</string>
    <key>LSApplicationCategoryType</key><string>public.app-category.music</string>
    <key>LSMinimumSystemVersion</key><string>${least:-15.0}</string>
    <key>NSHighResolutionCapable</key><true/>
    <key>NSLocalNetworkUsageDescription</key><string>To play music from your own server, on speakers at home, and on BitChord on your phone.</string>
    <key>NSBonjourServices</key><array><string>_googlecast._tcp</string><string>_bitchord._tcp</string></array>
</dict>
</plist>
P
    plutil -lint "$app/Info.plist"
    # Signed by nobody, but whole: a Mac calls an app damaged whose parts aren't sealed.
    codesign --force --sign - "$app/Resources/libonnxruntime.dylib"
    codesign --force --sign - "$out/BitChord.app"
    codesign --verify --strict "$out/BitChord.app"
    echo "$out/BitChord.app" ;;
MINGW* | MSYS*)
    cp -R "$from" "$out/BitChord"
    exe=$out/BitChord/bitchord.exe
    # A program with a window and not one of the console, which would get a black window beside its own.
    pe=$(od -An -tu4 -j60 -N4 "$exe" | tr -d ' ')
    [ "$(od -An -tu2 -j$((pe + 92)) -N2 "$exe" | tr -d ' ')" = 3 ] || { echo "$exe isn't what it should be" >&2; exit 1; }
    printf '\002' | dd of="$exe" bs=1 seek=$((pe + 92)) conv=notrunc 2> /dev/null
    # Microsoft's runtime, which not every PC has, and which may be passed on with a program.
    crt=$(ls -d "$(cygpath -u "$PROGRAMFILES")"/Microsoft\ Visual\ Studio/*/*/VC/Redist/MSVC/*/x64/Microsoft.VC*.CRT | sort -V | tail -1)
    for d in msvcp140 msvcp140_1 vcruntime140 vcruntime140_1; do cp "$crt/$d.dll" "$out/BitChord/"; done
    echo "$out/BitChord" ;;
*)
    cp -R "$from" "$out/BitChord"
    echo "$out/BitChord" ;;
esac
