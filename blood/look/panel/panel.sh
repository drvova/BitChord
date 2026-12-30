#!/usr/bin/env bash
# Renders the four things that turn on the app's panel of dots, and writes them into the app: some seconds.
# Needs what ../record/record.sh needed: `ba`, and a python with OpenCV as $PYTHON.   ./panel.sh OUT
set -eu
here=$(cd "$(dirname "$0")" && pwd); mkdir -p "$1"; out=$(cd "$1" && pwd); export BAKU_RUNTIME_DIR="$out/run"
cp "$here"/*.js "$out/"
one() {
  mkdir -p "$out/$1"
  ba --session "$1" session.reset --width 112 --height 112 --fps 24 > /dev/null
  ba --session "$1" script.run --path "$out/$1.js" --root "$out" --module_paths "[\"$out\"]" > /dev/null
  for i in $(seq 1 36); do ba --session "$1" render.frame --frame "$i" --engine CYCLES --device CPU --samples 48 --path "$out/$1/$i.png" > /dev/null; done
  ba --session "$1" session.shutdown > /dev/null
}
for n in phones tape radio pair; do one $n & done; wait
"${PYTHON:-python3}" "$here/pack.py" "$out" "$here/../../app"
