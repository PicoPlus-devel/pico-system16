#!/usr/bin/env bash
# Makes carousel_art.c and carousel_art.h, the pictures of the set menu (the
# game carousel), from your own ROM sets (the sets are not part of this
# project, so neither are pictures of the games):
#
#   tools/carousel_frames.sh <romroot> <outdir>
#
# <romroot> holds the folders GOLDNAXE, AURAIL, ALTBEAST, WB3, DDUX and SDI
# as on the SD card. The host harness runs each game to its title screen, the
# frame tools/carousel.txt names, into <outdir>/<game>/; then
# pico_shared/tools/mkcarousel.py scales them to the carousel's pictures. The
# frames were chosen with the versions tools/capture_footage.sh names.
set -euo pipefail
cd "$(dirname "$0")/.."

[ $# -eq 2 ] || { sed -n 2,12p "$0"; exit 1; }
roms=$1
out=$2

[ -x hosttest/s16_host ] || hosttest/build.sh

# shot <game> <frame>: that frame into $out/<game>
shot() {
    mkdir -p "$out/$1"
    ./hosttest/s16_host "$roms" "$1" "$(($2 + 1))" "$2" "$out/$1" > /dev/null 2>&1
    echo "$1 frame $2"
}
shot goldnaxe 780 # the red logo
shot aurail 300
shot altbeast 300 # the red logo
shot wb3 300
shot ddux 3300
shot sdi 720

python3 pico_shared/tools/mkcarousel.py tools/carousel.txt "$out" .
