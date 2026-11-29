#!/usr/bin/env bash
# Takes the pictures tools/mkartwork.py lays out from your own ROM sets (the
# sets are not part of this project, so neither are pictures of the games):
#
#   tools/capture_footage.sh <romroot> <outdir>
#
# <romroot> holds the folders GOLDNAXE, AURAIL, ALTBEAST, WB3, DDUX and SDI
# as on the SD card. The host harness plays each game, with a coin, START
# and the input of tools/screenshots.sh where the picture is from a game in
# play; each picture is a 320x240 PPM, the canvas, with the 320x224 picture
# in its middle. For every game there are two: title-<game>.ppm, its title
# screen, and play-<game>.ppm, a moment of play. The frames were chosen with
# goldnaxe (set 6), aurail (set 3), altbeast (set 8), wb3 (set 6), ddux1
# (set 1) and sdib; another version may show something else at the same
# frame. To change a part of the artwork, copy another frame over its name.
#
# From pico-tmnt's tools/capture_footage.sh.
set -euo pipefail
cd "$(dirname "$0")/.."

[ $# -eq 2 ] || { sed -n 2,16p "$0"; exit 1; }
roms=$1
out=$2
work="$out/frames"

[ -x hosttest/s16_host ] || hosttest/build.sh

# run <game> <frames> [harness options]: every 60th frame into $work/<game>
run() {
    local game=$1 frames=$2
    shift 2
    mkdir -p "$work/$game"
    ./hosttest/s16_host "$roms" "$game" "$frames" 60 "$work/$game" "$@" > /dev/null 2>&1
}
play=(--coin 1500 --start 1560 --play 1620)
run goldnaxe 1141
run aurail 1501
run altbeast 1801 "${play[@]}"
run wb3 2761 "${play[@]}"
run ddux 3301
run sdi 1261

grab() { cp "$work/$1/frame_$(printf %05d "$2").ppm" "$out/$3.ppm"; echo "$1 frame $2 -> $out/$3.ppm"; }
grab goldnaxe 780 title-goldnaxe   # the red logo
grab goldnaxe 1140 play-goldnaxe   # the demonstration: a fight in the woods
grab aurail 300 title-aurail
grab aurail 1500 play-aurail       # the demonstration: an explosion by the forest
grab altbeast 300 title-altbeast   # the red logo
grab altbeast 1800 play-altbeast   # Zeus raises the centurion
grab wb3 300 title-wb3
grab wb3 2760 play-wb3             # round 1, the islands
grab ddux 3300 title-ddux
grab ddux 900 play-ddux            # the demonstration: Bin at the clock shop
grab sdi 720 title-sdi
grab sdi 1260 play-sdi             # the demonstration: the satellites
