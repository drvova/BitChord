#!/bin/bash
# render.sh BLOODSHOT_CHECKOUT FRAMES_DIR [STEP] : makes the film's frames as PNGs, and goes on where it stopped.
# They count at 120 a second. STEP 1 makes all of them, 2 (as it is) those for 60 fps, 4 those for 30 fps.
# A rough set comes first, so the whole film can be looked at early. Needs KEYS_SCREENS, KEYS_TEXTURES and
# BLOODSHOT_OIDN_LIB (see README.md).
set -e
cd "$1"; mkdir -p "$2"
last=$(ffprobe -v error -show_entries format=duration -of csv=p=0 "${KEYS_WAV:?the music, from --audio-out}" | awk '{ n = $1 * 120; print int(n) + (n > int(n)) - 1 }')
for step in 16 4 2 1; do
    [ "$step" -ge "${3:-2}" ] || break
    todo=(); for f in $(seq 0 "$step" "$last"); do [ -s "$2/f$f.png" ] || todo+=("f$f"); done
    for ((i = 0; i < ${#todo[@]}; i += 14)); do
        part=$(mktemp -d "$2/part.XXXX"); some=("${todo[@]:i:14}")
        ./target/keys --stills "$part" --at "$(IFS=,; echo "${some[*]}")" --json > /dev/null
        mv "$part"/f*.png "$2/"; rm -r "$part"; echo "$(ls "$2" | grep -c png) are there"
    done
done
