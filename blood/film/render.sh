#!/bin/bash
# render.sh BLOODSHOT_CHECKOUT FRAMES_DIR : makes every frame of the film as a PNG, and goes on where it stopped.
# First every fourth one, so the whole film can be looked at early. Needs KEYS_SCREENS, KEYS_TEXTURES and
# BLOODSHOT_OIDN_LIB (see README.md).
set -e
cd "$1"; mkdir -p "$2"
last=$(ffprobe -v error -show_entries format=duration -of csv=p=0 "${KEYS_WAV:?the music, from --audio-out}" | awk '{ n = $1 * 30; print int(n) + (n > int(n)) - 1 }')
for from in 0 2 1 3; do
    todo=(); for f in $(seq $from 4 "$last"); do [ -s "$2/f$f.png" ] || todo+=("f$f"); done
    for ((i = 0; i < ${#todo[@]}; i += 14)); do
        part=$(mktemp -d "$2/part.XXXX"); some=("${todo[@]:i:14}")
        ./target/keys --stills "$part" --at "$(IFS=,; echo "${some[*]}")" --json > /dev/null
        mv "$part"/f*.png "$2/"; rm -r "$part"; echo "$(ls "$2" | grep -c png) of $((last + 1))"
    done
done
