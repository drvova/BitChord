#!/bin/sh
# Builds the desktop app into a folder of its own, target/desktop unless you name one.
set -eu
cd "$(dirname "$0")/.."
out=${1:-target/desktop}
mkdir -p "$out/fonts"
blood build bitchord.desktop.main -o "$out/bitchord"
# The Kotlin app's own typefaces, so there is one copy of them.
for cut in regular medium semibold bold; do cp "../app/src/main/res/font/sf_pro_display_$cut.otf" "$out/fonts/"; done
echo "$out/bitchord"
