#!/usr/bin/env bash
# Renders the place for a finger in a key, the volume's knob and the glass over the scale with Baku, and writes them into the app: half a minute.
# Needs `ba`, and a python with OpenCV as $PYTHON.   ./metal.sh OUT
set -eu
here=$(cd "$(dirname "$0")" && pwd); mkdir -p "$1"; out=$(cd "$1" && pwd); export BAKU_RUNTIME_DIR="$out/run"
cp "$here"/*.js "$here/../panel/common.js" "$out/"
one() {
  ba --session "$1" session.reset --width "$2" --height "$3" --fps 24 > /dev/null
  ba --session "$1" script.run --path "$out/$1.js" --root "$out" --module_paths "[\"$out\"]" > /dev/null
  ba --session "$1" render.frame --frame 1 --engine CYCLES --device CPU --samples "$4" --path "$out/$1.png" > /dev/null
  ba --session "$1" session.shutdown > /dev/null
}
one dish 384 384 128 & one glass 1024 64 96 & wait
one knob 384 384 256
"${PYTHON:-python3}" "$here/pack.py" "$out" "$here/../../app"
