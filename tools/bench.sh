#!/usr/bin/env bash
#
# FRANK Quest - each game's opening on the bench: starts game N of the list
# (0 = the first), lets it run, prints the frame rate, core 0's idle time
# and the mixer's load every 10 s, takes screenshots, goes back to the list.
#
# Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
# https://github.com/rh1tech/frank-quest
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Usage: tools/bench.sh N [SECONDS] [OUTDIR]   (the board on the launcher)
set -u
cd "$(dirname "$0")/.."
N=$1
SECS=${2:-40}
OUT=${3:-build/shots}
mkdir -p "$OUT"
steps=(tap 29 wait 1.5 tap 4a wait 0.3)
for ((k = 0; k < N; k++)); do steps+=(tap 51 wait 0.15); done
steps+=(tap 28 wait 8)
t=8
while [ $t -lt "$SECS" ]; do
    steps+=(wait 10 cmd perf)
    t=$((t + 10))
    [ $((t % 20)) -lt 10 ] && steps+=(shot "$OUT/game${N}_$t.png")
done
steps+=(shot "$OUT/game${N}_end.png" tap 44 wait 5)
python3 tools/fq.py "${steps[@]}" 2>&1 | grep -E "perf:|shot:|launching|rror|ssert|out of memory|FAIL|finished"
