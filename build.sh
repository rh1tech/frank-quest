#!/usr/bin/env bash
#
# FRANK Quest - ScummVM adventure games for RP2350
#
# Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
# https://github.com/rh1tech/frank-quest
# SPDX-License-Identifier: GPL-2.0-or-later
#
# build.sh - build the firmware (frank-sdk) for one board (frank-carma's).
#   ./build.sh [BOARD] [hid] [cmake options...]
#   BOARD: M1 M2 NA NB FZ FN Z0 OP AF OL PB (default M2)
#   default: the bench build, the USB CDC console on the native USB (~BOOT~,
#            keys and screenshots over the console; no USB input where the
#            native port is the only host, PS/2 works)
#   hid:     the release build, USB is the keyboard/mouse/gamepad host
#   e.g. ./build.sh M2 hid -DFRANK_VIDEO_OUT=vga
#        ./build.sh M2 hid -DFRANK_VIDEO_OUT=composite
#        ./build.sh M2 -DFQ_MHZ=378              (378 MHz)
# Output: build/<board>[-hid][-<option values>]/<board>_frank-quest_<output>_<MHz>.uf2
# FRANK_SDK=<dir> builds against another frank-sdk checkout than ./frank-sdk.
# CLEAN=1 starts the build directory over.
set -euo pipefail
cd "$(dirname "$0")"
[ -d "${PICO_SDK_PATH:-}" ] || PICO_SDK_PATH="$HOME/pico/pico-sdk"
export PICO_SDK_PATH
BOARD=M2
case "${1:-}" in [A-Za-z][A-Za-z0-9]) BOARD=$(echo "$1" | tr a-z A-Z); shift ;; esac
HID=0
if [ "${1:-}" = hid ]; then HID=1; shift; fi
b=$(echo "$BOARD" | tr A-Z a-z)
DIR=build/$b
[ $HID = 1 ] && DIR=$DIR-hid
for a in "$@"; do
    case "$a" in -D*=*) v=${a#*=}; DIR=$DIR-$(echo "$v" | tr A-Z a-z) ;; esac
done
CONSOLE=()
[ $HID = 0 ] && CONSOLE=(-DFRANK_CONSOLE=usb)
[ -n "${CLEAN:-}" ] && rm -rf "$DIR"
mkdir -p build
[ -f $DIR/build.ninja ] || \
    cmake -S . -B $DIR -G Ninja -DCMAKE_BUILD_TYPE=Release -DFRANK_BOARD=$BOARD \
        ${FRANK_SDK:+-DFRANK_SDK=$FRANK_SDK} ${CONSOLE[@]+"${CONSOLE[@]}"} "$@" > $DIR.cmake.log 2>&1 || \
    { cat $DIR.cmake.log; exit 1; }
if ! cmake --build $DIR ${TARGET:+--target $TARGET} > $DIR/build.log 2>&1; then
    grep -E "error|FAILED|overflow|undefined" $DIR/build.log | grep -v "^/opt\|^/Applications" | head -40
    echo "build failed: $DIR/build.log" >&2; exit 1
fi
grep -E "RAM:|SCRATCH|FLASH:|PSRAM:" $DIR/build.log | tail -6 || true
elf=$DIR/$(grep -o "${b}_frank-quest_[a-z0-9]*_[0-9]*\.elf" $DIR/build.ninja | head -1)
test -f "$elf"
arm-none-eabi-size "$elf" | tail -1 | \
    awk -v e="${elf%.elf}.uf2" '{printf "%s: text %d  data %d  bss %d\n", e, $1, $2, $3}'
