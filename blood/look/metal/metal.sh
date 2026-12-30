#!/usr/bin/env bash
# Renders with Baku what is metal, glass and light in the app, and writes it into the app: half a minute.
# Needs `ba`, and a python with OpenCV as $PYTHON.   ./metal.sh OUT [NAME ...]   With names, only those are rendered again.
set -eu
here=$(cd "$(dirname "$0")" && pwd); mkdir -p "$1"; out=$(cd "$1" && pwd); shift; only=" $* "; export BAKU_RUNTIME_DIR="$out/run"
cp "$here"/*.js "$out/"
one() {
  case "$only" in "  "|*" $1 "*) ;; *) return 0 ;; esac
  ba --session "$1" session.reset --width "$2" --height "$3" --fps 24 > /dev/null
  ba --session "$1" script.run --path "$out/$1.js" --root "$out" --module_paths "[\"$out\"]" > /dev/null
  ba --session "$1" render.frame --frame 1 --engine CYCLES --device CPU --samples "$4" --path "$out/$1.png" > /dev/null
  ba --session "$1" session.shutdown > /dev/null
}
one dish 384 384 128 & one glass 1024 64 96 & one upright 320 192 128 & wait
one lying 192 320 128 & one pit 1056 288 128 & one glow 240 320 256 & one grain 320 240 64 & wait
one slot 768 192 192 & one bead 256 256 192 & one knob 384 384 256 & one switch 256 256 128 & wait
"${PYTHON:-python3}" "$here/pack.py" "$out" "$here/../../app"
