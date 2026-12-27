#!/bin/bash
# The petka engine for the emulated board: OUT_DIR/petka_m33.elf, with the
# firmware's own compiler, flags, heap, file system and FatFs.
#   tools/petka/host/m33/build.sh OUT_DIR [more compiler flags]
# SPDX-License-Identifier: GPL-2.0-or-later
set -e
ROOT="$(cd "$(dirname "$0")/../../../.." && pwd)"; M=tools/petka/host/m33; FF=frank-sdk/drivers/storage/fatfs
OUT="$1"; shift
mkdir -p "$OUT/obj"
list() { awk -v n="set($1" '$0==n{f=1;next} /^\)/{f=0} f{print $1}' "$ROOT/cmake/scummvm_sources.cmake"; }
FILES="$(list COMMON_SOURCES; list GRAPHICS_SOURCES; list GUI_SOURCES; list IMAGE_SOURCES; list ENGINE_SOURCES; list PETKA_ENGINE_SOURCES; list AUDIO_SOURCES; list BASE_SOURCES
  echo src/video/video_decoder.cpp src/common/winexe_ne.cpp src/audio/null.cpp src/audio/mpu401.cpp src/audio/decoders/mp3.cpp src/backends/base-backend.cpp src/backends/fs/abstract-fs.cpp \
    src/backends/fs/rp2350/rp2350-fs.cpp src/backends/fs/rp2350/rp2350-fs-factory.cpp \
    src/backends/saves/default/default-saves.cpp src/backends/saves/savefile.cpp src/common/zlib.cpp src/graphics/scaler/thumbnail_intern.cpp \
    src/backends/events/default/default-events.cpp src/backends/timer/default/default-timer.cpp tools/petka/host/host_main.cpp \
    src/frank_quest_fs.c src/platform/fq_heap.c src/platform/fq_lock.c frank-sdk/platform/dlmalloc_frank.c \
    $FF/ff.c $FF/ffunicode.c $FF/ffsystem.c $M/board.c)"
CPU="-mcpu=cortex-m33 -mthumb -march=armv8-m.main+fp+dsp -mfloat-abi=softfp"
FLAGS="$CPU -g -O3 -DNDEBUG -w -ffunction-sections -fdata-sections -D__RP2350__=1 -DPICO_ON_DEVICE=1 -DPETKA_M33 -DPETKA_CHECK -DFRANK_OWN_HEAP=1
  -DCABAL_HAVE_STDINT_H=1 -DDISABLE_GUI=1 -DDISABLE_DEFAULT_AUDIOCD_MANAGER=1 -DCABAL_MINIMAL_AUDIO=1 -DCABAL_LOW_MEMORY=1 -DENABLE_PETKA=1 -DCABAL_VERSION=\"m33\"
  -I$ROOT/$M/stub -I$ROOT/$M -I$ROOT/tools/petka/host -I$ROOT -I$ROOT/src -I$ROOT/src/engines -I$ROOT/src/platform -I$ROOT/$FF $*"
export ROOT OUT FLAGS
one() { o="$OUT/obj/$(echo "$1" | tr / _).o"
  case "$1" in *.cpp) c="arm-none-eabi-g++ -std=gnu++17 -fno-exceptions -fno-unwind-tables -fno-rtti -fno-use-cxa-atexit";; *) c="arm-none-eabi-gcc -std=gnu11";; esac
  $c $FLAGS -c "$ROOT/$1" -o "$o" 2>"$o.log" || { echo "== $1"; grep -E 'error|fatal' -A3 "$o.log" | head -${ERRS:-12}; exit 1; }; }
export -f one
echo $FILES | tr ' ' '\n' | sort -u | xargs -P 10 -I{} bash -c 'one {}'
arm-none-eabi-g++ $CPU --specs=rdimon.specs -nostartfiles -Wl,--gc-sections -Wl,-Map="$OUT/petka_m33.map" -T "$ROOT/$M/board.ld" -o "$OUT/petka_m33.elf" "$OUT"/obj/*.o -Wl,--start-group -lstdc++ -lc -lm -lrdimon -lgcc -Wl,--end-group 2>&1 | grep -v 'warning\|note' | head -30
arm-none-eabi-size "$OUT/petka_m33.elf"
