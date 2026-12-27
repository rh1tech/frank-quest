#!/bin/bash
# FRANK Quest: Red Comrades Save the Galaxy (petka1), the PC game's three CDs
# into the folder the board plays.
#
#   tools/petka/convert.sh OUT_DIR SOURCE...
#
#   OUT_DIR  the game's folder, to copy to the card as /quest/petka1
#   SOURCE   the CDs, in any mix: archives (.rar .zip .7z) with an image in
#            them, images (.mdf .bin .iso), or folders (a mounted CD, or its
#            files). The game's files in data1.cab are found and unpacked.
#
# Needs a C++20 compiler, python3, ffmpeg, 7zz (or 7z) and unshield:
#   brew install ffmpeg sevenzip unshield
# The unpacked CDs take about 4 GB in $TMPDIR while it runs.
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
die() { echo "convert.sh: $*" >&2; exit 1; }
[ $# -ge 2 ] || { sed -n '5,14s/^# \{0,1\}//p' "$0"; exit 2; }
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="$1"; shift
Z=$(command -v 7zz || command -v 7z) || die "7zz is missing"
for t in ffmpeg unshield python3 c++; do command -v $t >/dev/null || die "$t is missing"; done
for s in "$@"; do [ -e "$s" ] || die "no $s"; done

W=$(mktemp -d "${TMPDIR:-/tmp}/petka.XXXXXX")
trap 'rm -rf "$W"' EXIT
mkdir -p "$OUT"
c++ -std=c++20 -O3 -pthread -o "$W/petka_convert" "$HERE/petka_convert.cpp"

# an image of 2352-byte sectors (.mdf, .bin) -> its 2048 bytes of data each
toiso() {
    python3 -I -c '
import sys
SYNC = b"\0" + b"\xff" * 10 + b"\0"
with open(sys.argv[1], "rb") as i, open(sys.argv[2], "wb") as o:
    raw = i.read(12) == SYNC
    i.seek(0)
    while True:
        b = i.read(2352 * 4096)
        if not b: break
        if raw:
            at = [p + (24 if b[p + 15] == 2 else 16) for p in range(0, len(b) - 2351, 2352)]
            b = b"".join(b[p:p + 2048] for p in at)
        o.write(b)
' "$1" "$2"
}

unpack() {   # source, its number: the files end up in $W/N/cd
    local src="$1" d="$W/$2" img
    mkdir -p "$d/cd"
    if [ -f "$src" ]; then
        case "$(echo "$src" | tr A-Z a-z)" in
        *.rar|*.zip|*.7z)
            mkdir "$d/ar"
            bsdtar -xf "$src" -C "$d/ar" 2>/dev/null || "$Z" x -y -o"$d/ar" "$src" >/dev/null ;;
        *) mkdir "$d/ar"; ln -s "$(cd "$(dirname "$src")" && pwd)/$(basename "$src")" "$d/ar/" ;;
        esac
        img=$(find "$d/ar" \( -type f -o -type l \) \( -iname '*.mdf' -o -iname '*.bin' -o -iname '*.iso' \) | head -1)
        if [ -n "$img" ]; then
            toiso "$img" "$d/cd.iso"
            "$Z" x -y -o"$d/cd" "$d/cd.iso" -x'!DirectX' >/dev/null
            rm -rf "$d/ar" "$d/cd.iso"
        else
            rmdir "$d/cd"; mv "$d/ar" "$d/cd"
        fi
        src="$d/cd"
    fi
    echo "$src" > "$d/dirs"
    local cab
    cab=$(find "$src" -type f -iname data1.cab | head -1)
    if [ -n "$cab" ]; then
        mkdir "$d/cab"
        unshield -d "$d/cab" x "$cab" >/dev/null
        echo "$d/cab" >> "$d/dirs"
    fi
}

echo "Unpacking"
n=0; pids=()
for s in "$@"; do n=$((n + 1)); unpack "$s" $n & pids+=($!); done
for p in "${pids[@]}"; do wait "$p" || die "a source cannot be unpacked"; done
DIRS=()
while IFS= read -r d; do DIRS+=("$d"); done < <(cat "$W"/*/dirs)

find_one() { find "${DIRS[@]}" -type f -iname "$1" | head -1; }
missing=
for f in main flc1 flc2 flc3 wav1 wav2 wav3 bgs1 bgs2 bgs3 sfx1 sfx2 sfx3 music1 music2 music3 \
         speech1 speech2 speech3 chap21 chap22; do
    [ -n "$(find_one $f.str)" ] || missing="$missing $f.str"
done
[ -z "$missing" ] || die "not found in the sources:$missing"

echo "The game"
"$W/petka_convert" "$OUT" "${DIRS[@]}"
echo "The videos"
pids=()
for v in intro buka skif adv credits; do
    f=$(find_one $v.avi)
    if [ -n "$f" ]; then "$W/petka_convert" -v "$OUT/$v.avi" "$f" 12 & pids+=($!)
    else echo "no $v.avi: the game does without it"; fi
done
for p in ${pids[@]+"${pids[@]}"}; do wait "$p" || die "a video cannot be converted"; done
du -sh "$OUT"
echo "Done: copy $OUT to the card as /quest/petka1"
