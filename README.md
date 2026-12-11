# FRANK Quest

Official page: **[frank.rh1.tech](https://frank.rh1.tech/)** — hub for all FRANK boards and firmware.

A ScummVM adventure-game engine running on the RP2350, on [frank-sdk](https://github.com/rh1tech/frank-sdk): HDMI (with sound), VGA or composite video, I2S/PWM/HDMI audio, USB and PS/2 input, an SD card game launcher and an in-game settings window.

Derived from [Cabal](https://github.com/project-cabal/cabal), a community-maintained fork of [ScummVM](https://www.scummvm.org/) by Eugene Sandulenko, Max Horn, Travis Howell and many others.

## Screenshots

| | |
|---|---|
| ![Welcome](screenshots/welcome.png) | ![Game list](screenshots/launcher.png) |
| Welcome screen with the boot log | Game list (F11) |
| ![Settings, sound](screenshots/settings_sound.png) | ![Settings, game](screenshots/settings_game.png) |
| Settings window (F12) over Full Throttle | Saving and loading from the settings |
| ![Gobliiins](screenshots/gobliins.png) | ![Legend of Kyrandia](screenshots/kyra.png) |
| Gobliiins (GOB) | Legend of Kyrandia (KYRA) |
| ![Leisure Suit Larry](screenshots/larry.png) | ![Full Throttle](screenshots/throttle.png) |
| Leisure Suit Larry (SCI) | Full Throttle (SCUMM v7) |
| ![Full Throttle](screenshots/throttle2.png) | |
| Full Throttle, action sequence | |

## Supported engines

| Engine  | Games |
|---------|-------|
| AGI     | Sierra AGI titles (King's Quest I–III, Space Quest I–II, Leisure Suit Larry I, Police Quest I, Manhunter, Mixed-Up Mother Goose, ...) |
| SCI     | Sierra SCI0 / SCI1 titles (King's Quest IV–VI, Space Quest III–V, Leisure Suit Larry II–V, Police Quest II–III, Quest for Glory I–III, ...) |
| SCUMM   | Lucasfilm SCUMM v1–v7 (Maniac Mansion, Zak McKracken, Indiana Jones and the Last Crusade, Loom, The Secret of Monkey Island, Monkey Island 2, Indiana Jones and the Fate of Atlantis, Day of the Tentacle, Sam & Max Hit the Road, Full Throttle) |
| GOB     | Coktel Vision games (Gobliiins, Gobliins 2, Goblins 3, Bargon Attack, Lost in Time, Ween, ...) |
| KYRA    | Westwood Studios Kyrandia 1 (Legend of Kyrandia) and Hand of Fate |

> SCUMM v7's Full Throttle works (iMUSE Digital + SMUSH). The Dig and Curse of Monkey Island (SCUMM v7/v8) are not yet built.

## Hardware platform

FRANK Quest is built on [frank-sdk](https://github.com/rh1tech/frank-sdk) (the `frank-sdk/`
submodule): clocks, PSRAM, the heap's base, the console, hang recovery, video, sound, the
microSD card, USB and PS/2 input all come from it, for every board it knows that has a
picture and 8 MB of PSRAM:

| Board | Hardware | Video | Sound |
|-------|----------|-------|-------|
| `M2`  | [FRANK](https://rh1.tech/projects/frank?area=about) / [Murmulator 2.0](https://murmulator.ru) (FRANK, PGA, MegaFRANK, miniFRANK) | HDMI, VGA, composite | HDMI, I2S DAC, PWM |
| `M1`  | Murmulator 1.x + Pico 2 | HDMI, VGA | HDMI, I2S DAC, PWM |
| `NA`, `NB` | FRANK Next rev A / rev B | HDMI | HDMI, TLV320 |
| `FZ`  | FRANK Z0 | HDMI | HDMI, TLV320, PCM5122 HAT |
| `FN`  | FRANK Nano | HDMI | HDMI |
| `Z0`  | Waveshare RP2350-PiZero | HDMI | HDMI, PCM5122 HAT, I2S, PWM |
| `PC`  | Olimex PICO-PC + Pico 2 | HDMI, VGA | HDMI, PWM |
| `OL`  | Olimex RP2350pc | HDMI | HDMI, ES8311 |
| `AF`  | Adafruit Fruit Jam | HDMI | HDMI, TLV320 |

Pins live only in `frank-sdk/boards/*.yaml` (tables in `frank-sdk/docs/boards/`).

### How it runs

- **Core 0**: ScummVM (the engines, the launcher, the menus), USB host, PS/2, the SD card.
- **Core 1**: the video output's interrupt and, between its interrupts, ScummVM's mixer
  (every engine's synthesisers: the AdLib emulation, iMUSE, the digital streams). The
  engine never waits for the sound, and a slow frame never starves it.
- **Video**: two 320x240 8-bit frame buffers in SRAM, flipped at vertical blank with
  their palette; the game's screen surface is in SRAM too. Only the rows that changed
  since a buffer was last shown are copied into it, and a frame with nothing new is not
  composed at all.
- **Sound**: mixed at 22050 Hz (or 44100, a setting) and filtered up to 44.1 kHz, out
  through HDMI (data islands), the board's I2S DAC or codec, or PWM.
- **Memory**: every allocation a game makes goes to its own PSRAM heap (7.5 MB), which is
  made anew when the game ends: the next game starts on a clean heap, without a reboot.

## Features

- Welcome screen with the boot log, and a game launcher in the look of the adventure
  games it starts (a night over Daventry and Melee Island, palette-cycled stars and sea)
- **F11**: the game list over the paused game: Esc goes back to it, another game starts instead (Ctrl+Alt+Del leaves for the list)
- **F12**: the settings window over the paused game: sound output and volumes, subtitles
  and text speed, saving and loading, mouse and gamepad speed, frame counter, CPU clock
- HDMI with sound, VGA (HSTX or PIO) and composite builds
- USB keyboards, mice and gamepads (also through a hub), PS/2 keyboard and mouse, NES/SNES
  pads; a gamepad moves the pointer and clicks
- Saves in `/quest/saves`, one set per game; settings in `/quest/frank-quest.ini`
- Hang recovery and safe mode (frank-sdk): a stuck board reboots by itself and reports where

## Hardware requirements

- An RP2350 board from the table above, with 8 MB of PSRAM (mandatory: ScummVM's state does
  not fit in 520 KB of SRAM)
- A microSD card (FAT32 or exFAT)
- A USB or PS/2 keyboard and mouse, or a gamepad

## How to use

### SD card setup

1. Format an SD card as FAT32 or exFAT.
2. Create a top-level directory called `quest`.
3. Copy each game's data files into a subdirectory of `quest/`. The subdirectory name has to match one of the names below, otherwise the launcher won't pick it up.
4. Insert the SD card and power on the device.

### Game directory names

The selector matches each `quest/<dir>` against the table below. The first matching entry wins, so when there are several aliases for the same game, the first one is the canonical pick. Names are case-insensitive.

#### SCUMM (LucasArts)

| Directory     | Game                                          | Notes |
|---------------|-----------------------------------------------|-------|
| `mi1`         | Monkey Island 1 (VGA floppy)                  | needs `000.LFL` |
| `mi1ega`      | Monkey Island 1 (EGA floppy)                  | needs `000.LFL` |
| `loom`        | Loom (VGA)                                    | needs `000.LFL` |
| `mi1cd` or `monkey` | Monkey Island 1 (CD talkie)             | needs `monkey.000` |
| `mi2` or `monkey2` | Monkey Island 2: LeChuck's Revenge       | needs `monkey2.000` |
| `atlantis` or `indy4` | Indiana Jones and the Fate of Atlantis | needs `atlantis.000` |
| `dott` or `tentacle` | Day of the Tentacle                    | needs `tentacle.000` |
| `samnmax` or `sam` | Sam & Max Hit the Road                   |       |
| `ft` or `fulltp` | Full Throttle                              | needs `ft.la0` |

#### SCI (Sierra SCI0 / SCI1)

| Directory      | Game                                |
|----------------|-------------------------------------|
| `kq1`          | King's Quest I                      |
| `kq4`          | King's Quest IV                     |
| `kq5`          | King's Quest V                      |
| `kq6`          | King's Quest VI                     |
| `lsl1`         | Leisure Suit Larry 1                |
| `lsl2`         | Leisure Suit Larry 2                |
| `lsl3`         | Leisure Suit Larry 3                |
| `lsl5`         | Leisure Suit Larry 5                |
| `lsl6`         | Leisure Suit Larry 6                |
| `sq1`          | Space Quest I                       |
| `sq3`          | Space Quest III                     |
| `sq4`          | Space Quest IV                      |
| `sq5`          | Space Quest V                       |
| `pq1`          | Police Quest I                      |
| `pq2`          | Police Quest II                     |
| `pq3`          | Police Quest III                    |
| `qfg1` / `qfg1vga` | Quest for Glory I (EGA / VGA)   |
| `qfg2`         | Quest for Glory II                  |
| `qfg3`         | Quest for Glory III                 |
| `iceman`       | Codename: ICEMAN                    |
| `laurabow`     | Laura Bow: Colonel's Bequest        |
| `laurabow2`    | Laura Bow 2: Dagger of Amon Ra      |
| `longbow`      | Conquests of the Longbow            |
| `ecoquest`     | EcoQuest                            |
| `ecoquest2`    | EcoQuest 2                          |
| `freddy`       | Freddy Pharkas                      |
| `jones`        | Jones in the Fast Lane              |
| `pepper`       | Pepper's Adventures in Time         |
| `slater`       | Slater & Charlie Go Camping         |
| `castlebrain`  | Castle of Dr. Brain                 |
| `islandbrain`  | Island of Dr. Brain                 |
| `mothergoose`  | Mixed-Up Mother Goose               |
| `camelot`      | Conquests of Camelot                |

#### KYRA (Westwood)

| Directory                                  | Game                                   |
|--------------------------------------------|----------------------------------------|
| `kyra1` / `kyr1` / `kyrandia`              | Legend of Kyrandia 1                   |
| `kyra2` / `kyr2` / `kyrandia2` / `handoffate` | Legend of Kyrandia 2: Hand of Fate  |

#### GOB (Coktel Vision)

| Directory   | Game                               |
|-------------|------------------------------------|
| `gob1`      | Gobliiins                          |
| `gob2`      | Gobliins 2                         |
| `gob3`      | Goblins 3                          |
| `gob`       | Gobliiins (auto-detect)            |

#### AGI (pre-SCI Sierra)

| Directory | Game                          |
|-----------|-------------------------------|
| `agi`     | Generic / fan-made AGI title  |

> **Probe files matter.** SCUMM detectors check for a specific resource file in the directory (`000.LFL`, `monkey.000`, `tentacle.000`, etc). If you renamed or split the game's data files, the selector skips the directory.

Example layout:

```
SD:/
└── quest/
    ├── monkey/        ← MI1 CD talkie
    │   ├── monkey.000
    │   └── monkey.001
    ├── dott/          ← Day of the Tentacle
    │   ├── tentacle.000
    │   └── ...
    ├── kq6/           ← King's Quest VI
    │   ├── resource.000
    │   ├── resource.map
    │   └── ...
    └── kyra1/         ← Legend of Kyrandia 1
        ├── kyra.dat
        └── ...
```

### Boot flow

1. **Welcome screen.** The title, the boot log (board, clocks, SD card, sound) in a framed
   dialog. Any key skips it (Settings > Display > Skip welcome skips it for good).
2. **Game list.** Every game found under `/quest`, its engine beside it. Up/Down, Page
   Up/Down, Home/End or the first letter of a name to choose, **Enter** or a click to play,
   **F12** for the settings. The game played last is selected at power-on.
3. **Game.** The chosen ScummVM engine runs; **F11** shows the list over it (Esc returns to the game).

### In-game

| Key                  | Action |
|----------------------|--------|
| Cursor keys / mouse  | Game input (engine-specific) |
| Esc                  | Skip dialogue / cutscene |
| F12                  | Settings window (the game pauses) |
| F11                  | Game list over the paused game: Esc returns, Enter on another game switches |
| Ctrl+Alt+Del         | Leave the game for the game list |

Gamepad: the d-pad or the left stick moves the pointer, A is the left button, B the right
one, Start is Esc, Select opens the settings, Y is `.` (skip a line), X is Enter, LB is F9
and RB F5 (SCUMM's own menu).

### Settings (F12)

| Page     | Settings |
|----------|----------|
| Sound    | Master volume, music, effects, speech, the output (Auto, HDMI, I2S DAC, PWM, speaker, headphones, DAC HAT: switched at once), mixer rate |
| Game     | Subtitles, text speed, save and load (slots 1-9), back to the game list |
| Controls | Mouse speed, gamepad pointer speed |
| Display  | Frame counter, skip the welcome screen |
| System   | CPU clock (from the next start; a clock that fails falls back by itself), about, restart |

*Save settings* writes them to `/quest/frank-quest.ini`.

## Building

### Prerequisites

1. The [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk) 2.x (`PICO_SDK_PATH`,
   default `~/pico/pico-sdk`), the ARM GCC toolchain, `cmake`, `ninja`, `picotool`.
2. The frank-sdk submodule: `git submodule update --init`.

### Build

```bash
./build.sh                         # M2, the bench build: USB CDC console, PS/2 input
./build.sh M2 hid                  # M2, the release build: USB is the keyboard/mouse/pad host
./build.sh M2 hid -DFRANK_VIDEO_OUT=vga
./build.sh M2 hid -DFRANK_VIDEO_OUT=composite
./build.sh M1 hid                  # any board: M1 M2 NA NB FZ FN Z0 PC TW AF OL
./build.sh M2 -DFQ_OVERCLOCK=OFF   # 378 MHz instead of 504
CLEAN=1 ./build.sh M2              # start the build directory over
```

Output: `build/<board>[-hid][-<options>]/<board>_frank-quest_<output>_<MHz>.uf2`.

### Release builds

```bash
./release.sh           # the version in version.txt
./release.sh 1.01      # set the version first
```

Every board and output into `releases/<board>_frank-quest_<output>_<MHz>_<MAJOR>_<MINOR>.uf2`.

### Flashing

```bash
./flash.sh build/m2    # a running bench build is sent ~BOOT~, then picotool loads the image
```

### The bench

A bench build (`./build.sh` without `hid`) has the frank-sdk console on the native USB
port: `~BOOT~`, `~RST~` and `~C command~` (`~C help~` lists them). `tools/fq.py` drives it:

```bash
tools/fq.py tap 28 wait 10 cmd perf shot build/game.png   # Enter, 10 s, the load, a screenshot
tools/bench.sh 3 40                                       # game 3 of the list for 40 s, its load
tools/prof.py 0                                           # where core 0 spends its time
```

Commands: `perf` (frames a second, core 0's idle time, the mixer's share of core 1), `fps`
(the counter on screen), `shot`, `key`/`tap`/`click`/`btn`/`move` (input), `ls`, `tone`,
`mem`, `stack`, `prof`/`prof1`, and frank-sdk's own (`clocks`, `bootinfo`, `sd`, `keys`...).

## Troubleshooting

### Device won't boot / blank HDMI

- Check the board has 8 MB PSRAM and that the image is for your board (its name starts with the board's id).
- A monitor that shows nothing with HDMI sound: hold **DEL** at power-on (or press it on the welcome screen or the game list). The picture becomes plain DVI and the sound moves to the board's DAC, saved for later boots; Settings > Sound > Output brings HDMI sound back.
- Try 378 MHz: Settings > System > CPU clock, or `./build.sh M2 hid -DFQ_OVERCLOCK=OFF`.

### USB keyboard / mouse not detected

- Use a release (`hid`) build: on M1/M2/PC/Z0 the native USB port is either the console
  (bench builds) or the USB host (release builds), never both. PS/2 works in both.

### A game doesn't appear in the selector

- The directory name has to match the table in [Game directory names](#game-directory-names) above.
- For SCUMM titles, the listed probe file (`000.LFL`, `monkey.000`, `tentacle.000`, ...) has to be present and readable.
- A bench build's console logs each scanned directory (`~C ls /quest~` lists the folder).

### Slow boot or game scan

- Keep `quest/` reasonable. The selector enumerates the SD card on every boot and probes every subdirectory.

## License

Copyright © 2026 Mikhail Matveev <<xtreme@rh1.tech>>

Code authored for FRANK Quest is licensed under the GNU General Public License, version 3 or later (GPL-3.0-or-later). See [LICENSE](LICENSE).

The bulk of `src/` comes from upstream Cabal (a fork of ScummVM) and stay under their original ScummVM license terms: primarily GPL-2.0-or-later, with LGPL-2.1-or-later, BSD, and GPLv3-with-font-exception parts as noted per file. The upstream license texts are kept verbatim:

| File                                  | What it covers |
|---------------------------------------|----------------|
| [COPYING](COPYING)                    | GNU GPL v2, primary ScummVM / Cabal license |
| [COPYING.LGPL](COPYING.LGPL)          | GNU LGPL v2.1, selected ScummVM components |
| [COPYING.BSD](COPYING.BSD)            | BSD-style, selected ScummVM components (e.g. NDS port, MPEG decoder) |
| [COPYING.FREEFONT](COPYING.FREEFONT)  | GNU GPL v3 with font embedding exception, bundled GNU FreeFont |
| [COPYRIGHT](COPYRIGHT)                | Cabal / ScummVM contributor list |

Each source file carries an SPDX identifier in its header. When in doubt, the file header is authoritative. The root `LICENSE` covers original FRANK Quest code only; upstream code keeps its original ScummVM-derived terms.

Selected non-Cabal third-party components carry their own headers:

| Component                            | Path                          | License |
|--------------------------------------|-------------------------------|---------|
| frank-sdk (board support, drivers)   | `frank-sdk/`                  | MIT, third-party parts under their own (see its LICENSE) |
| 6x8 font (frank-msx)                 | `src/ui/font6x8.c`            | GPL-3.0-or-later |

## Acknowledgments

| Project | Author(s) | License | Used for |
|---------|-----------|---------|----------|
| [Cabal](https://github.com/project-cabal/cabal) | Project Cabal contributors | GPL-2.0-or-later | Engine code (AGI, SCI, SCUMM, GOB, KYRA) and ScummVM common runtime |
| [ScummVM](https://www.scummvm.org/) | The ScummVM team | GPL-2.0-or-later | Upstream of Cabal: adventure-game engines, common runtime, GUI |
| [frank-sdk](https://github.com/rh1tech/frank-sdk) | Mikhail Matveev and its sources | MIT | Boards, clocks, PSRAM, video, sound, SD card, USB, PS/2, recovery |
| [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk) | Raspberry Pi Foundation | BSD-3-Clause | HAL, HSTX, PIO, DMA, multicore |
| [TinyUSB](https://github.com/hathach/tinyusb) | Ha Thach | MIT | USB host (in frank-sdk) |
| [FatFs](http://elm-chan.org/fsw/ff/) | ChaN | Custom permissive | FAT32/exFAT (in frank-sdk) |
| [dlmalloc](http://gee.cs.oswego.edu/dl/html/malloc.html) | Doug Lea | Public domain | Heaps (in frank-sdk) |

Special thanks to:

- The Cabal maintainers for keeping ScummVM's pre-1.x engines portable.
- Eugene Sandulenko, Max Horn, Travis Howell, and the wider ScummVM team for two decades of adventure-game preservation.
- DnCraptor and the Murmulator community for the M1 / M2 hardware reference designs.
- The Raspberry Pi Foundation for the RP2350 and Pico SDK.
- Sierra On-Line and LucasArts for the original games.

## Author

Mikhail Matveev <<xtreme@rh1.tech>>

[https://rh1.tech](https://rh1.tech) | [GitHub](https://github.com/rh1tech/frank-quest)
