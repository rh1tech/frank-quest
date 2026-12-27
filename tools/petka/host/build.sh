#!/bin/bash
# FRANK Quest: petka_host (host_main.cpp), into the directory given.
#   tools/petka/host/build.sh OUT_DIR [more compiler flags, as -fsanitize=address]
# SPDX-License-Identifier: GPL-2.0-or-later
set -e
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
OUT="$1"; shift
mkdir -p "$OUT/obj"
list() { awk -v n="set($1" '$0==n{f=1;next} /^\)/{f=0} f{print $1}' "$ROOT/cmake/scummvm_sources.cmake"; }
FILES="$(list COMMON_SOURCES; list GRAPHICS_SOURCES; list GUI_SOURCES; list IMAGE_SOURCES; list ENGINE_SOURCES; list PETKA_ENGINE_SOURCES
  list AUDIO_SOURCES
  echo src/video/video_decoder.cpp src/common/winexe_ne.cpp src/base/plugins.cpp src/base/version.cpp src/audio/audiostream.cpp src/audio/mixer.cpp src/audio/rate.cpp src/audio/null.cpp \
    src/audio/musicplugin.cpp src/audio/mididrv.cpp src/audio/mpu401.cpp src/audio/decoders/wave.cpp src/audio/decoders/adpcm.cpp src/audio/decoders/pcm.cpp src/audio/decoders/mp3.cpp \
    src/backends/base-backend.cpp src/backends/fs/abstract-fs.cpp src/backends/fs/stdiostream.cpp src/backends/fs/posix/posix-fs.cpp \
    src/backends/fs/posix/posix-fs-factory.cpp src/backends/saves/default/default-saves.cpp src/backends/saves/savefile.cpp src/common/zlib.cpp \
    src/graphics/scaler/thumbnail_intern.cpp src/backends/events/default/default-events.cpp src/backends/timer/default/default-timer.cpp \
    tools/petka/host/host_main.cpp)"
FLAGS="-std=gnu++17 -O1 -g -w -fno-rtti -DPOSIX -DHAVE_CONFIG_H -Wno-register -DCABAL_HAVE_STDINT_H=1 -DDISABLE_GUI=1 -DDISABLE_DEFAULT_AUDIOCD_MANAGER=1 -DCABAL_MINIMAL_AUDIO=1 -DCABAL_LOW_MEMORY=1 -DENABLE_PETKA=1
  -DCABAL_VERSION=\"host\" -I$ROOT/tools/petka/host -I$ROOT -I$ROOT/src -I$ROOT/src/engines $*"
export ROOT OUT FLAGS
one() { o="$OUT/obj/$(echo "$1" | tr / _).o"; c++ $FLAGS -MMD -c "$ROOT/$1" -o "$o" 2>"$o.log" || { echo "== $1"; grep -E 'error|fatal' -A3 "$o.log" | head -${ERRS:-12}; exit 1; }; }
export -f one
echo $FILES | tr ' ' '\n' | sort -u | xargs -P 10 -I{} bash -c 'one {}'
c++ $* -Wl,-dead_strip -o "$OUT/petka_host" "$OUT"/obj/*.o
echo "$OUT/petka_host"
