#!/usr/bin/env bash
# Makes the screenshots of the README (docs/screenshots/*.png) from your own
# ROM sets with the host harness:
#
#   hosttest/build.sh
#   tools/screenshots.sh <romroot>      # the folder with GOLDNAXE, AURAIL, ...
#
# Each game in its attract mode or played with scripted input (a coin,
# start, then mostly right, attacking and jumping): the frames of
# tools/capture_footage.sh. The 320x224 picture, cut from the canvas, doubled
# to 640x448.
#
# From pico-tmnt's tools/screenshots.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
ROMROOT=${1:?usage: tools/screenshots.sh <romroot>}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
mkdir -p docs/screenshots
run() { # <game> <frames> [harness options]: every 60th frame
  local game=$1 frames=$2
  shift 2
  ./hosttest/s16_host "$ROMROOT" "$game" "$frames" 60 "$OUT/$game" "$@" > /dev/null 2>&1
}
play=(--coin 1500 --start 1560 --play 1620)
run goldnaxe 1141
run aurail 1501
run altbeast 1801 "${play[@]}"
run wb3 2761 "${play[@]}"
run ddux 3301
run sdi 1261
shot() { # <game> <frame> <name>
  local f
  f=$(printf '%s/%s/frame_%05d' "$OUT" "$1" "$2")
  python3 - "$f.ppm" <<'PY'
import sys
p = sys.argv[1]
d = open(p, 'rb').read()
parts = d.split(b'\n', 3)
w, h = map(int, parts[1].split())
px = parts[3][:w * h * 3]
top = (h - 224) // 2
open(p, 'wb').write(b'P6\n%d 224\n255\n' % w + px[top * w * 3:(top + 224) * w * 3])
PY
  python3 hosttest/ppm2png.py --x2 "$f.ppm" > /dev/null
  mv "$f.png" "docs/screenshots/$3.png"
}
shot goldnaxe 1140 goldnaxe-fight
shot aurail 1500 aurail-forest
shot altbeast 1800 altbeast-zeus
shot wb3 2760 wb3-islands
shot ddux 900 ddux-clockshop
shot sdi 1260 sdi-satellites
ls -l docs/screenshots
