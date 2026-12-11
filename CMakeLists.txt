#
# FRANK Quest - ScummVM adventure games for RP2350, on frank-sdk
#
# Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
# https://github.com/rh1tech/frank-quest
#
# Derived from Cabal (https://github.com/project-cabal/cabal).
# SPDX-License-Identifier: GPL-2.0-or-later
#
# ./build.sh [BOARD] [hid] [cmake options]
#
# The boards and outputs are frank-carma's: every frank-sdk board with a
# picture and 8 MB of PSRAM (M1 M2 NA NB FZ FN Z0 PC TW AF OL; TW is unstable
# in frank-sdk, -DFRANK_ALLOW_UNSTABLE=ON to build it), HDMI on each, VGA on
# M1, M2 and PC (-DFRANK_VIDEO_OUT=vga; -DFRANK_VGA_BACKEND=hstx|pio),
# composite on M2 (-DFRANK_VIDEO_OUT=composite). The board code (clocks,
# PSRAM, the console, recovery, video, sound, the microSD, USB, PS/2) is
# frank-sdk's (the frank-sdk submodule).
#
cmake_minimum_required(VERSION 3.19)

set(FQ_BOARDS M1 M2 NA NB FZ FN Z0 PC TW AF OL)
set(FRANK_BOARD "M2" CACHE STRING "Board: ${FQ_BOARDS}")
string(TOUPPER "${FRANK_BOARD}" FRANK_BOARD)
if(NOT FRANK_BOARD IN_LIST FQ_BOARDS)
    message(FATAL_ERROR "frank-quest: FRANK_BOARD must be one of ${FQ_BOARDS}")
endif()

# The USB ports (frank-carma's). Where the native port is the only USB host
# (M1, M2, PC, NA, NB, TW, OL, Z0) it stays the keyboard/mouse/gamepad host:
# no console on M1/M2/PC/Z0 (their UART0 pins are the PS/2 mouse's), the UART
# on NA/NB, TW and OL. A bench build takes -DFRANK_CONSOLE=usb (no USB input,
# PS/2 and the console's keys only; build.sh without hid). FN, FZ and AF have
# a device-only native port: the host is PIO-USB.
if(NOT DEFINED FRANK_CONSOLE)
    if(FRANK_BOARD MATCHES "^(M1|M2|PC|Z0|FZ|FN|AF)$")
        set(FRANK_CONSOLE none CACHE STRING "Console: usb, uart or none")
    elseif(FRANK_BOARD MATCHES "^(NA|NB|TW|OL)$")
        set(FRANK_CONSOLE uart CACHE STRING "Console: usb, uart or none")
    endif()
endif()
if(NOT DEFINED FRANK_USB_HOST AND FRANK_BOARD MATCHES "^(M1|M2|PC|NA|NB|TW|OL|Z0)$")
    if(FRANK_CONSOLE STREQUAL "usb")
        set(FRANK_USB_HOST none CACHE STRING "USB host: native, pio or none")
    else()
        set(FRANK_USB_HOST native CACHE STRING "USB host: native, pio or none")
    endif()
endif()

if(NOT FRANK_SDK)
    set(FRANK_SDK ${CMAKE_CURRENT_LIST_DIR}/frank-sdk)
endif()
include(${FRANK_SDK}/cmake/board.cmake)

set(FRANK_VIDEO_OUT "hdmi" CACHE STRING "Video output: hdmi, vga or composite")
if(FRANK_VIDEO_OUT STREQUAL "vga" AND NOT FRANK_BOARD MATCHES "^(M1|M2|PC)$")
    message(FATAL_ERROR "frank-quest: VGA is on M1, M2 and PC")
endif()
if(FRANK_VIDEO_OUT STREQUAL "composite" AND NOT FRANK_BOARD STREQUAL "M2")
    message(FATAL_ERROR "frank-quest: composite is on M2")
endif()

# Clocks (frank-carma's). Overclocked: 504 MHz, or the board's highest (TW:
# 378). Not: 378, or 252 where that is all the output takes (PIO HDMI
# divides clk_sys by a whole number of 252 MHz: M1, Z0). Every 640x480
# output needs clk_sys a multiple of 126 MHz.
option(FQ_OVERCLOCK "Overclocked (504 MHz) instead of 378 MHz" ON)
set(_pio_hdmi OFF)
if(FRANK_VIDEO_OUT STREQUAL "hdmi" AND (FRANK_BOARD_VIDEO_BACKEND STREQUAL "pio" OR FRANK_HDMI_BACKEND STREQUAL "pio"
        OR FRANK_HDMI_BACKEND STREQUAL "murm"))
    set(_pio_hdmi ON)
endif()
if(FRANK_VIDEO_OUT STREQUAL "composite" AND NOT FQ_OVERCLOCK)
    message(STATUS "frank-quest: composite runs at 504 MHz only: overclocked")
    set(FQ_OVERCLOCK ON)
endif()
if(FQ_OVERCLOCK)
    if(FRANK_BOARD STREQUAL "TW")
        set(FQ_CPU_MHZ 378)
    else()
        set(FQ_CPU_MHZ 504)
    endif()
elseif(FRANK_BOARD STREQUAL "TW" OR _pio_hdmi)
    set(FQ_CPU_MHZ 252)
else()
    set(FQ_CPU_MHZ 378)
endif()
set(FQ_MHZ "" CACHE STRING "clk_sys in MHz (252, 378, 504) instead of FQ_OVERCLOCK's")
if(FQ_MHZ)
    set(FQ_CPU_MHZ ${FQ_MHZ})
endif()
if(FQ_CPU_MHZ GREATER_EQUAL 504)
    set(FQ_VREG VREG_VOLTAGE_1_65)
elseif(FQ_CPU_MHZ GREATER_EQUAL 378)
    set(FQ_VREG VREG_VOLTAGE_1_50)
else()
    set(FQ_VREG VREG_VOLTAGE_1_10)
endif()
# the image's name: <board>_frank-quest_<output>_<MHz>.uf2 (vgapio: VGA on
# PIO; dvi: frank-sdk's murm, plain DVI over PIO)
set(FQ_OUT_NAME ${FRANK_VIDEO_OUT})
if(FRANK_VIDEO_OUT STREQUAL "vga" AND FRANK_VGA_BACKEND STREQUAL "pio")
    set(FQ_OUT_NAME vgapio)
endif()
if(FRANK_VIDEO_OUT STREQUAL "hdmi" AND FRANK_HDMI_BACKEND STREQUAL "murm")
    set(FQ_OUT_NAME dvi)
endif()
set(FQ_IMAGE frank-quest_${FQ_OUT_NAME}_${FQ_CPU_MHZ})
message(STATUS "frank-quest: ${FRANK_BOARD}, ${FRANK_VIDEO_OUT}, ${FQ_CPU_MHZ} MHz, console ${FRANK_CONSOLE}")

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

include(${FRANK_SDK_DIR}/pico_sdk_import.cmake)

project(frank-quest C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

# version.txt holds "MAJOR MINOR" (release.sh writes it): "1 1" is 1.01. A
# change to it configures every build directory again.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/version.txt)
file(READ "${CMAKE_CURRENT_LIST_DIR}/version.txt" FQ_VERSION_RAW)
string(STRIP "${FQ_VERSION_RAW}" FQ_VERSION_RAW)
string(REGEX REPLACE "[ \t]+" ";" FQ_VERSION_PARTS "${FQ_VERSION_RAW}")
list(GET FQ_VERSION_PARTS 0 FQ_VERSION_MAJOR)
list(GET FQ_VERSION_PARTS 1 FQ_VERSION_MINOR)
math(EXPR FQ_VERSION_MINOR "${FQ_VERSION_MINOR}")
if(FQ_VERSION_MINOR LESS 10)
    set(FQ_VERSION "${FQ_VERSION_MAJOR}.0${FQ_VERSION_MINOR}")
else()
    set(FQ_VERSION "${FQ_VERSION_MAJOR}.${FQ_VERSION_MINOR}")
endif()
message(STATUS "frank-quest ${FQ_VERSION} for ${FRANK_BOARD} (${FRANK_BOARD_NAME})")

pico_sdk_init()

add_subdirectory(${FRANK_SDK_DIR} frank-sdk)

include(cmake/scummvm_sources.cmake)

# the platform: frank-sdk underneath, the launcher and the menus on top
set(FQ_PLATFORM_SOURCES
    src/platform/fq_main.cpp
    src/platform/fq_heap.c
    src/platform/fq_lock.c
    src/platform/fq_video.c
    src/platform/fq_sound.c
    src/platform/fq_input.c
    src/platform/fq_cfg.c
    src/platform/fq_shot.c
    src/ui/font6x8.c
    src/ui/fui_video.c
    src/ui/fui_gfx.c
    src/ui/fui_input.c
    src/ui/fui_shell.c
    src/ui/fui_menu.cpp
    src/frank_quest_main.cpp
    src/frank_quest_games.cpp
    src/frank_quest_fs.c
)

add_executable(frank-quest
    ${FQ_PLATFORM_SOURCES}
    ${COMMON_SOURCES}
    ${GRAPHICS_SOURCES}
    ${GUI_SOURCES}
    ${VIDEO_SOURCES}
    ${IMAGE_SOURCES}
    ${AUDIO_SOURCES}
    ${BASE_SOURCES}
    ${ENGINE_SOURCES}
    ${AGI_ENGINE_SOURCES}
    ${GOB_ENGINE_SOURCES}
    ${KYRA_ENGINE_SOURCES}
    ${SCI_ENGINE_SOURCES}
    ${SCUMM_ENGINE_SOURCES}
    ${SCUMM_7_8_SOURCES}
    ${BACKEND_SOURCES}
)

target_include_directories(frank-quest PRIVATE
    src
    src/engines
    src/platform
    src/ui
)

# Code the video interrupt or core 1's loop runs must stay in SRAM: no calls
# to newlib's memcpy/memset from loops GCC recognises.
set_source_files_properties(src/platform/fq_video.c src/platform/fq_sound.c
    PROPERTIES COMPILE_OPTIONS "-fno-tree-loop-distribute-patterns")

target_compile_definitions(frank-quest PRIVATE
    FRANK_CPU_MHZ=${FQ_CPU_MHZ}
    FRANK_VREG=${FQ_VREG}
    FQ_VERSION="${FQ_VERSION}"
    CABAL_VERSION="${FQ_VERSION}"
    FQ_BOARD_ID="${FRANK_BOARD}"
    FQ_BOARD_NAME="${FRANK_BOARD_NAME}"
    FRANK_OWN_HEAP=1        # src/platform/fq_heap.c: a game heap wiped when a game ends
    PICO_MALLOC_PANIC=0
    PICO_HEAP_SIZE=0
    FRANK_CONSOLE_LINE=256
    FRANK_VIDEO_NO_HIRES=1  # 320x240 only: no 640x480 line buffers
    PSXV_MAX_W=640
    FRANK_AUDIO_RING=2048
    SDCARD_CLK_FAST_MHZ=42
    $<$<STREQUAL:${FRANK_USB_HOST},pio>:PIO_USB_EP_POOL_CNT=12>
    $<$<STREQUAL:${FRANK_VIDEO_OUT},hdmi>:FQ_AUDIO_DEFAULT_HDMI=1>

    # Screen
    CABAL_SCREEN_WIDTH=320
    CABAL_SCREEN_HEIGHT=200

    # Game engines
    ENABLE_AGI=1
    ENABLE_GOB=1
    ENABLE_SCI=1
    ENABLE_KYRA=1
    ENABLE_SCUMM=1
    ENABLE_SCUMM_7_8=1

    CABAL_LOW_MEMORY=1
    PICO_ON_DEVICE=1
    __RP2350__=1
    CABAL_HAVE_STDINT_H=1
    DISABLE_GUI=1
    DISABLE_DEFAULT_AUDIOCD_MANAGER=1
    CABAL_MINIMAL_AUDIO=1
)
target_compile_options(frank-quest PRIVATE -Wno-psabi)

target_link_libraries(frank-quest
    pico_stdlib pico_multicore pico_sync hardware_dma hardware_flash hardware_watchdog
    frank_video frank_audio frank_storage frank_input)
frank_firmware(frank-quest NAME ${FQ_IMAGE})
# a 32 KB main stack (frank-sdk's): the deepest use measured is under 8 KB (~C stack~)
frank_linker_script(frank-quest STACK_KB 32)
# The sound mix's hot code in SRAM: core 1 runs it from its loop, and from
# flash it fought core 0 (the engine) for the 16 KB XIP cache. The MAME OPL
# emulator (every AdLib game), the rate converters, the mixer: about 22 KB.
set(_fq_ld ${CMAKE_CURRENT_BINARY_DIR}/frank-quest_memmap_frank.ld)
file(READ ${_fq_ld} _fq_ld_text)
option(FQ_MIXER_IN_SRAM "The sound mix's hot code in SRAM" ON)
if(FQ_MIXER_IN_SRAM)
string(REPLACE "*(EXCLUDE_FILE(*libgcc.a:_udivmoddi4.o" "*(EXCLUDE_FILE(*mame.cpp.o *rate.cpp.o *mixer.cpp.o *libgcc.a:_udivmoddi4.o"
    _fq_ld_text "${_fq_ld_text}")
endif()
file(WRITE ${_fq_ld} "${_fq_ld_text}")
