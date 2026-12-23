#!/usr/bin/env bash
#
# FRANK Quest - ScummVM adventure games for RP2350
#
# Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
# https://github.com/rh1tech/frank-quest
# SPDX-License-Identifier: GPL-2.0-or-later
#
# release.sh - the release firmware, every board and output (frank-carma's
# matrix; build.sh hid: USB is the keyboard/mouse/gamepad host).
#
# Usage: ./release.sh [VERSION]   VERSION "A.BB" (default: version.txt, as it is)
# Output: releases/<board>_frank-quest_<output>_<MHz>_A_BB.uf2 for
#   HDMI:      M1 M2 NA NB FZ FN Z0 OP AF OL PB
#   VGA:       M1 M2 OP PB (HSTX where the board has it), M2 on PIO (vgapio)
#   composite: M2; PB on its one pin (cvbs)
#   each at 504 MHz (cvbs 501); the HDMI image is plain DVI while the sound is not on HDMI
# No game data is included: each game goes to its own folder under /quest
# on the SD card (README.md).
#
set -euo pipefail
cd "$(dirname "$0")"
if [ -n "${1:-}" ]; then
    MAJOR=${1%%.*}
    MINOR=$((10#${1#*.}))
    echo "$MAJOR $MINOR" > version.txt
fi
read -r MAJOR MINOR < version.txt
VER=$(printf "%d_%02d" "$MAJOR" "$MINOR")
VARIANTS=(
    "M1" "M2" "NA" "NB" "FZ" "FN" "Z0" "OP" "AF" "OL" "PB"
    "M1 -DFRANK_VIDEO_OUT=vga"
    "M2 -DFRANK_VIDEO_OUT=vga"
    "OP -DFRANK_VIDEO_OUT=vga"
    "PB -DFRANK_VIDEO_OUT=vga"
    "M2 -DFRANK_VIDEO_OUT=vga -DFRANK_VGA_BACKEND=pio"
    "M2 -DFRANK_VIDEO_OUT=composite"
    "PB -DFRANK_VIDEO_OUT=cvbs"
)
mkdir -p releases
rm -f releases/*_frank-quest_*_"$VER".uf2
for v in "${VARIANTS[@]}"; do
    set -- $v
    b=$(echo "$1" | tr A-Z a-z)
    shift
    dir=build/$b-hid
    for a in "$@"; do dir=$dir-$(echo "${a#*=}" | tr A-Z a-z); done
    echo "== $b $*"
    CLEAN=1 ./build.sh "$b" hid "$@" | tail -1
    uf2=$(ls "$dir"/"${b}"_frank-quest_*.uf2 | head -1)
    out=releases/$(basename "${uf2%.uf2}")_$VER.uf2
    cp "$uf2" "$out"
    echo "   $out"
done
ls -la releases/*_"$VER".uf2
