#!/bin/sh
# Checks the ways to a DAC that `blood test` can't reach: the Mac's against a stand-in for CoreAudio, with any C compiler,
# and Windows' against stand-ins for its devices, with MinGW, and in Wine where there is no Windows.
#   run.sh [folder for what is made]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
cd "$here"
inc="-I../vendor/opus/include -I../vendor/opus/celt -I../vendor/opus/silk -I../vendor/opus/silk/float -I../vendor/opus/src -I../vendor/opus -I../vendor/faad/include -I../vendor/faad/libfaad"
cc=${BLOOD_CC:-${CC:-clang}}
win=${MINGW:-x86_64-w64-mingw32-gcc}
for c in opus faad dolby; do $cc -std=gnu2x -O2 -w $inc -c ../$c.c -o "$out/$c.o"; done
$cc -std=gnu2x -g -O1 -w -Wno-multichar ${CHECK_FLAGS:-} $inc -Imac exact_mac.c "$out/opus.o" "$out/faad.o" "$out/dolby.o" -o "$out/exact_mac" -lm -lpthread -ldl
(cd "$out" && ./exact_mac)
command -v "$win" >/dev/null || { echo "no MinGW, so Windows' part was not checked"; exit 0; }
for c in opus faad dolby; do $win -std=gnu2x -O2 -w $inc -c ../$c.c -o "$out/$c.win.o"; done
$win -std=gnu2x -g -O1 -w $inc exact_windows.c "$out/opus.win.o" "$out/faad.win.o" "$out/dolby.win.o" -o "$out/exact_windows.exe" -lole32 -luser32 -lcfgmgr32 -lavrt -lws2_32 -lbcrypt -static
$win -std=gnu2x -g -O1 -w -DPOLLED $inc exact_windows.c "$out/opus.win.o" "$out/faad.win.o" "$out/dolby.win.o" -o "$out/exact_polled.exe" -lole32 -luser32 -lcfgmgr32 -lavrt -lws2_32 -lbcrypt -static
# Debian's Wine 9 falls over with TMPDIR set.
(cd "$out" && env -u TMPDIR -u TMP -u TEMP WINEDEBUG="${WINEDEBUG:--all}" ${WINE:-wine} ./exact_windows.exe)
