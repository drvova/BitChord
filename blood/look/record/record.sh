#!/usr/bin/env bash
# Renders the twelve records a song without a cover can have, and writes them into the app.
# Needs `ba` 0.7.5 (https://github.com/anomalyco/baku), a headless Blender, and a Python with OpenCV as PYTHON.
# About ten minutes on four cores without a graphics card.   ./record.sh OUT
set -eu
here=$(cd "$(dirname "$0")" && pwd); mkdir -p "$1"; out=$(cd "$1" && pwd); export BAKU_RUNTIME_DIR="$out/run"
# The vinyl, and the label.
inks=(e0382c:ffd58a f0701e:fff0cf e8a400:7a2a5c 7fa61e:fff2b0 12935c:ffd9a8 0d9c94:ffe07a 1487c8:ffd0a0 1f57e0:ffb04d 5b3fe0:ff9fb4 9a35d0:ffd76a d62f9a:b8f0e4 e01f5a:ffd9b8)
cp "$here/common.js" "$out/"
for i in "${!inks[@]}"; do
  [ -s "$out/$i.png" ] && continue
  sed "s/#VINYL/#${inks[$i]%:*}/; s/#LABEL/#${inks[$i]#*:}/" "$here/record.js" > "$out/$i.js"
  ba --session "record$i" session.reset --width 560 --height 560 --fps 24 > /dev/null
  ba --session "record$i" script.run --path "$out/$i.js" --root "$out" --module_paths "[\"$out\"]" > /dev/null
  ba --session "record$i" render.frame --engine CYCLES --device CPU --samples 48 --path "$out/$i.png" > /dev/null
  ba --session "record$i" session.shutdown > /dev/null
  echo "$i"
done
"${PYTHON:-python3}" - "$out" "$here/../../app/record_art.blood" <<'P'
import base64, sys, cv2
out, to = sys.argv[1:]
rows = []
for i in range(12):
    p = cv2.resize(cv2.imread(f"{out}/{i}.png"), (512, 512), interpolation=cv2.INTER_AREA)
    rows.append('    "' + base64.b64encode(cv2.imencode(".jpg", p, [cv2.IMWRITE_JPEG_QUALITY, 84])[1]).decode() + '"\n')
open(to, "w").write("/// Written by `look/record/record.sh`: do not edit.\nnamespace bitchord.cover\n\n/// Twelve records of coloured vinyl, each a JPEG of 512 by 512.\npriv const RECORDS: [str; 12] = [\n" + "".join(rows) + "]\n")
print("picture bytes", sum(map(len, rows)))
P
