#!/usr/bin/env bash
# Build the host harnesses:
#   hosttest/s16_storetest - the flash store (pico_shared's flashstore_core.c) against s16_load, for every set
#   hosttest/s16_host    - the System 16B core (CPUs, sound board, video, ROM loader)
#
# The core in s16/ has no Pico dependencies; this compiles it for Linux
# with ASan. Drop -fsanitize=address (and use -O2) for timing measurements:
#   OPT="-O2" hosttest/build.sh
# With SDL2 installed (libsdl2-dev), s16_host also gets live mode (--live,
# hosttest/host_sdl.c): a window, sound and the keyboard.
set -euo pipefail
cd "$(dirname "$0")/.."

SDL=()
if pkg-config --exists sdl2 2>/dev/null; then
  SDL=(-DHOST_SDL=1 $(pkg-config --cflags sdl2))
  SDL_LIBS=$(pkg-config --libs sdl2)
  echo "SDL2 $(pkg-config --modversion sdl2) found: s16_host with live mode (--live)"
else
  SDL_LIBS=
  echo "SDL2 not found: s16_host without live mode (install libsdl2-dev for --live)"
fi

OPT=${OPT:--O1 -g -fsanitize=address -fno-omit-frame-pointer}
COMMON=(
  $OPT -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare
  -D_DEFAULT_SOURCE -DS16_M68K_PROFILE=1 ${DEFS:-}
  -I s16 -I s16/musashi -I third_party/miniz -I pico_shared
  -DMINIZ_NO_STDIO -DMINIZ_NO_TIME -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_DEFLATE_APIS
  -DMINIZ_NO_ZLIB_APIS -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES
)
CFLAGS=("${COMMON[@]}" -std=c11)
# Musashi's generated code is not warning-free
MUSASHI_FLAGS=(-Wno-unused-variable -Wno-unused-function -Wno-unused-but-set-variable -Wno-implicit-fallthrough)

C_SRC=(
  s16/z80.c
  s16/s16.c
  s16/s16_mcu.c
  s16/mcs51.c
  s16/fd1089.c
  s16/s16_sets.c
  s16/s16_load.c
  s16/s16_video.c
  s16/s16_sound.c
  s16/s16_input.c
  s16/ym2151.c
  s16/upd7759.c
  s16/romload.c
  s16/s16_flash.c
  pico_shared/flashstore_core.c
  third_party/miniz/miniz.c
)
MUSASHI=(
  s16/musashi/m68kcpu.c
  s16/musashi/m68kops.c
)

mkdir -p hosttest/obj
OBJS=()
for f in "${C_SRC[@]}"; do
  o="hosttest/obj/$(basename "$f" .c).o"
  gcc "${CFLAGS[@]}" -c "$f" -o "$o"
  OBJS+=("$o")
done
for f in "${MUSASHI[@]}"; do
  o="hosttest/obj/$(basename "$f" .c).o"
  gcc "${CFLAGS[@]}" "${MUSASHI_FLAGS[@]}" -c "$f" -o "$o"
  OBJS+=("$o")
done
gcc "${CFLAGS[@]}" "${SDL[@]}" -c hosttest/s16_host.c -o hosttest/obj/s16_host.o
HOSTOBJ=(hosttest/obj/s16_host.o)
if [ ${#SDL[@]} -gt 0 ]; then
  gcc "${CFLAGS[@]}" "${SDL[@]}" -c hosttest/host_sdl.c -o hosttest/obj/host_sdl.o
  HOSTOBJ+=(hosttest/obj/host_sdl.o)
fi
gcc "${CFLAGS[@]}" "${HOSTOBJ[@]}" "${OBJS[@]}" $SDL_LIBS -lm -o hosttest/s16_host
echo "built hosttest/s16_host"
gcc "${CFLAGS[@]}" -c hosttest/s16_storetest.c -o hosttest/obj/s16_storetest.o
STORE_OBJS=(hosttest/obj/s16_sets.o hosttest/obj/s16_load.o hosttest/obj/romload.o hosttest/obj/s16_flash.o
            hosttest/obj/flashstore_core.o hosttest/obj/fd1089.o hosttest/obj/miniz.o)
gcc "${CFLAGS[@]}" hosttest/obj/s16_storetest.o "${STORE_OBJS[@]}" -lm -o hosttest/s16_storetest
echo "built hosttest/s16_storetest"
