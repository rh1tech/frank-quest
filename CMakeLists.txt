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
# picture and 8 MB of PSRAM (M1 M2 NA NB FZ FN Z0 OP AF OL PB), HDMI on each,
# VGA on M1, M2, OP and PB (-DFRANK_VIDEO_OUT=vga; -DFRANK_VGA_BACKEND=hstx|pio),
# composite on M2 (-DFRANK_VIDEO_OUT=composite) and PB (cvbs, one pin). The board code (clocks,
# PSRAM, the console, recovery, video, sound, the microSD, USB, PS/2) is
# frank-sdk's (the frank-sdk submodule).
#
cmake_minimum_required(VERSION 3.19)

set(FQ_BOARDS M1 M2 NA NB FZ FN Z0 OP AF OL PB)
set(FRANK_BOARD "M2" CACHE STRING "Board: ${FQ_BOARDS}")
string(TOUPPER "${FRANK_BOARD}" FRANK_BOARD)
if(NOT FRANK_BOARD IN_LIST FQ_BOARDS)
    message(FATAL_ERROR "frank-quest: FRANK_BOARD must be one of ${FQ_BOARDS}")
endif()

# The USB ports (frank-carma's). Where the native port is the only USB host
# (M1, M2, OP, PB, NA, NB, OL, Z0) it stays the keyboard/mouse/gamepad host:
# no console on M1/M2/OP/PB/Z0 (their UART0 pins are the PS/2 mouse's), the UART
# on NA/NB and OL. A bench build takes -DFRANK_CONSOLE=usb (no USB input,
# PS/2 and the console's keys only; build.sh without hid). FN, FZ and AF have
# a device-only native port: the host is PIO-USB.
if(NOT DEFINED FRANK_CONSOLE)
    if(FRANK_BOARD MATCHES "^(M1|M2|OP|PB|Z0|FZ|FN|AF)$")
        set(FRANK_CONSOLE none CACHE STRING "Console: usb, uart or none")
    elseif(FRANK_BOARD MATCHES "^(NA|NB|OL)$")
        set(FRANK_CONSOLE uart CACHE STRING "Console: usb, uart or none")
    endif()
endif()
if(NOT DEFINED FRANK_USB_HOST AND FRANK_BOARD MATCHES "^(M1|M2|OP|PB|NA|NB|OL|Z0)$")
    if(FRANK_CONSOLE STREQUAL "usb")
        set(FRANK_USB_HOST none CACHE STRING "USB host: native, pio or none")
    elseif(FRANK_BOARD STREQUAL "Z0")
        # both its USB-C sockets: the native one and the one marked PIO-USB
        set(FRANK_USB_HOST both CACHE STRING "USB host: native, pio, both or none")
    else()
        set(FRANK_USB_HOST native CACHE STRING "USB host: native, pio or none")
    endif()
endif()

if(NOT FRANK_SDK)
    set(FRANK_SDK ${CMAKE_CURRENT_LIST_DIR}/frank-sdk)
endif()
include(${FRANK_SDK}/cmake/board.cmake)

set(FRANK_VIDEO_OUT "hdmi" CACHE STRING "Video output: hdmi, vga, composite or cvbs")
if(FRANK_VIDEO_OUT STREQUAL "vga" AND NOT FRANK_BOARD MATCHES "^(M1|M2|OP|PB)$")
    message(FATAL_ERROR "frank-quest: VGA is on M1, M2, OP and PB")
endif()
if(FRANK_VIDEO_OUT STREQUAL "cvbs" AND NOT FRANK_BOARD STREQUAL "PB")
    message(FATAL_ERROR "frank-quest: cvbs is on PB")
endif()
if(FRANK_VIDEO_OUT STREQUAL "composite" AND NOT FRANK_BOARD STREQUAL "M2")
    message(FATAL_ERROR "frank-quest: composite is on M2")
endif()

# Clocks: 504 MHz, or 378 (F12; -DFQ_MHZ=378 makes it the image's) where the
# output takes it. PIO HDMI and DVI divide clk_sys by a whole number of 252
# MHz (M1, Z0) and composite is made for 504 (cvbs: 501): fixed there.
set(FQ_CPU_FIXED 0)
set(FQ_MHZ "504" CACHE STRING "clk_sys in MHz: 504 or 378")
if(NOT FQ_MHZ MATCHES "^(378|504)$")
    message(FATAL_ERROR "frank-quest: FQ_MHZ must be 504 or 378")
endif()
set(FQ_CPU_MHZ ${FQ_MHZ})
if(FRANK_VIDEO_OUT STREQUAL "hdmi" AND (FRANK_BOARD_VIDEO_BACKEND STREQUAL "pio" OR FRANK_HDMI_BACKEND STREQUAL "pio"
        OR FRANK_HDMI_BACKEND STREQUAL "murm" OR FRANK_BOARD MATCHES "^(M1|Z0)$"))
    set(FQ_CPU_FIXED 1)
    set(FQ_CPU_MHZ 504)
elseif(FRANK_VIDEO_OUT STREQUAL "composite")
    set(FQ_CPU_FIXED 1)
    set(FQ_CPU_MHZ 504)
elseif(FRANK_VIDEO_OUT STREQUAL "cvbs")
    set(FQ_CPU_FIXED 1)
    set(FQ_CPU_MHZ 501)
endif()
if(FQ_CPU_MHZ GREATER 378)
    set(FQ_VREG VREG_VOLTAGE_1_65)
else()
    set(FQ_VREG VREG_VOLTAGE_1_50)
endif()
# the CRT look's tables: AF has no SRAM for them
set(FQ_CRT 1)
if(FRANK_BOARD STREQUAL "AF")
    set(FQ_CRT 0)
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

# The freeware games' engines and ScummVM's tables take 3 MB: not on the
# boards with 4 MB of flash (M1, OP). Kyrandia's kyra.dat comes from the card there.
set(_fq_full ON)
if(PICO_FLASH_SIZE_BYTES)
    math(EXPR _fq_flash "${PICO_FLASH_SIZE_BYTES}")
    if(_fq_flash LESS 8388608)
        set(_fq_full OFF)
    endif()
endif()
option(FQ_FREEWARE "Engines of the freeware games, and ScummVM's tables, in flash (needs 8 MB)" ${_fq_full})
message(STATUS "frank-quest: freeware engines and tables ${FQ_FREEWARE}")

add_subdirectory(${FRANK_SDK_DIR} frank-sdk)

include(cmake/scummvm_sources.cmake)

# the platform: frank-sdk underneath, the launcher and the menus on top
set(FQ_PLATFORM_SOURCES
    src/platform/fq_main.cpp
    src/engine_data.S
    src/platform/fq_heap.c
    src/platform/fq_lock.c
    src/platform/fq_video.c
    src/platform/fq_sound.c
    src/platform/fq_input.c
    src/platform/fq_cfg.c
    src/platform/fq_shot.c
    src/ui/font6x8.c
    src/ui/quest_ui.cpp
    src/ui/ui_hal_quest.c
    src/ui/ui_core.c
    src/ui/gfx.c
    src/ui/palette.c
    src/ui/fonts.c
    src/ui/theme.c
    src/ui/questlogo.c
    src/ui/scene.c
    src/ui/welcome.c
    src/ui/browser.c
    src/ui/browser_view.c
    src/ui/ingame.c
    src/ui/settings_ui.c
    src/ui/quest_info.c
    src/ui/quest_pic.c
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
    ${FREEWARE_COMMON_SOURCES}
    ${SKY_ENGINE_SOURCES}
    ${QUEEN_ENGINE_SOURCES}
    ${LURE_ENGINE_SOURCES}
    ${DRASCULA_ENGINE_SOURCES}
    ${DREAMWEB_ENGINE_SOURCES}
    ${PETKA_ENGINE_SOURCES}
    ${BACKEND_SOURCES}
)

target_include_directories(frank-quest PRIVATE
    src
    src/engines
    src/platform
    src/ui
    src/ui/fonts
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
    FRANK_VIDEO_CRT=${FQ_CRT}
    FQ_CPU_FIXED=${FQ_CPU_FIXED}
    PSXV_MAX_W=640
    FRANK_AUDIO_RING=2048
    SDCARD_CLK_FAST_MHZ=42
    $<$<STREQUAL:${FRANK_USB_HOST},pio>:PIO_USB_EP_POOL_CNT=12>
    $<$<STREQUAL:${FRANK_VIDEO_OUT},hdmi>:FQ_AUDIO_DEFAULT_HDMI=1>

    # Screen
    CABAL_SCREEN_WIDTH=320
    CABAL_SCREEN_HEIGHT=200

    # Game engines
    PICO_USE_MALLOC_MUTEX=0   # fq_heap.c has its own lock, and frees from inside a full malloc
    ENABLE_AGI=1
    ENABLE_GOB=1
    ENABLE_SCI=1
    ENABLE_KYRA=1
    ENABLE_SCUMM=1
    ENABLE_SCUMM_7_8=1
    $<$<BOOL:${FQ_FREEWARE}>:FQ_FREEWARE=1>
    $<$<BOOL:${FQ_FREEWARE}>:ENABLE_SKY=1>
    $<$<BOOL:${FQ_FREEWARE}>:ENABLE_QUEEN=1>
    $<$<BOOL:${FQ_FREEWARE}>:ENABLE_LURE=1>
    $<$<BOOL:${FQ_FREEWARE}>:ENABLE_DRASCULA=1>
    $<$<BOOL:${FQ_FREEWARE}>:ENABLE_DREAMWEB=1>
    $<$<BOOL:${FQ_FREEWARE}>:ENABLE_PETKA=1>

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
# The freeware games' engines: their static data (33 KB, Queen's tables most
# of it) in PSRAM
set(_fq_data "")
set(_fq_bss "")
foreach(_e sky queen lure drascula dreamweb petka)
    string(APPEND _fq_data "        */engines/${_e}/*.o(.data .data.*)\n")
    string(APPEND _fq_bss "        */engines/${_e}/*.o(.bss .bss.* COMMON)\n")
endforeach()
string(APPEND _fq_bss "        *unarj.cpp.o(.bss .bss.*)\n")
string(REPLACE "        *(.psram_data*)\n" "        *(.psram_data*)\n${_fq_data}" _fq_ld_text "${_fq_ld_text}")
string(REPLACE "        *(SORT_BY_ALIGNMENT(SORT_BY_NAME(.psram_bss*)))\n"
    "        *(SORT_BY_ALIGNMENT(SORT_BY_NAME(.psram_bss*)))\n${_fq_bss}" _fq_ld_text "${_fq_ld_text}")
file(WRITE ${_fq_ld} "${_fq_ld_text}")

# engine_data.S takes in dists/engine-data
set_source_files_properties(src/engine_data.S PROPERTIES
    COMPILE_OPTIONS "-Wa,-I${CMAKE_CURRENT_LIST_DIR}"
    OBJECT_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/dists/engine-data/KYRA.DAT;${CMAKE_CURRENT_LIST_DIR}/dists/engine-data/queen.tbl;${CMAKE_CURRENT_LIST_DIR}/dists/engine-data/lure.dat;${CMAKE_CURRENT_LIST_DIR}/dists/engine-data/drascula.dat")
