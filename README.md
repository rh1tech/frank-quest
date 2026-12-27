<a href="https://frank2350.com/"><img src="https://raw.githubusercontent.com/rh1tech/frank/master/.github/frank-banner.svg" alt="FRANK: small boards that run old computers and consoles. frank2350.com, rh1.tech, by Mikhail Matveev" width="100%"></a>

<p align="center"><a href="https://frank2350.com/"><b>frank2350.com</b></a> · <a href="https://frank2350.com/firmware">All firmware</a> · <a href="https://rh1.tech/">rh1.tech</a></p>

# FRANK Quest

A ScummVM adventure-game engine running on the RP2350, on [frank-sdk](https://github.com/rh1tech/frank-sdk): HDMI (with sound), VGA or composite video, I2S/PWM/HDMI audio, USB and PS/2 input, an SD card game list and 640x480 menus over the paused game.

Derived from [Cabal](https://github.com/project-cabal/cabal), a community-maintained fork of [ScummVM](https://www.scummvm.org/) by Eugene Sandulenko, Max Horn, Travis Howell and many others.

## Screenshots

| | |
|---|---|
| ![Welcome](screenshots/welcome.png) | ![Game list](screenshots/launcher.png) |
| Welcome screen | The game list, each game at the scene it was left at |
| ![Paused](screenshots/paused.png) | ![Settings](screenshots/settings.png) |
| F12 over a paused game | The settings |
| ![Save slots](screenshots/slots.png) | ![Full Throttle](screenshots/throttle.png) |
| Save slots with pictures | Full Throttle (SCUMM v7) |
| ![Gobliiins](screenshots/gobliins.png) | ![Legend of Kyrandia](screenshots/kyra.png) |
| Gobliiins (GOB) | Legend of Kyrandia (KYRA) |
| ![Leisure Suit Larry](screenshots/larry.png) | ![Full Throttle](screenshots/throttle2.png) |
| Leisure Suit Larry (SCI) | Full Throttle, an action sequence |

## Supported engines

| Engine  | Games |
|---------|-------|
| AGI     | Sierra AGI titles (King's Quest I–III, Space Quest I–II, Leisure Suit Larry I, Police Quest I, Manhunter, Mixed-Up Mother Goose, ...) |
| SCI     | Sierra SCI0 / SCI1 titles (King's Quest IV–VI, Space Quest III–V, Leisure Suit Larry II–V, Police Quest II–III, Quest for Glory I–III, ...) |
| SCUMM   | Lucasfilm SCUMM v1–v8 (Maniac Mansion, Zak McKracken, Indiana Jones and the Last Crusade, Loom, The Secret of Monkey Island, Monkey Island 2, Indiana Jones and the Fate of Atlantis, Day of the Tentacle, Sam & Max Hit the Road, Full Throttle, The Dig, The Curse of Monkey Island) |
| GOB     | Coktel Vision games (Gobliiins, Gobliins 2, Goblins 3, Bargon Attack, Lost in Time, Ween, ...) |
| KYRA    | Westwood Studios Kyrandia 1 (Legend of Kyrandia) and Hand of Fate |
| SKY, QUEEN, LURE, DRAS, DREAM | The games their makers gave away: Beneath a Steel Sky, Flight of the Amazon Queen, Lure of the Temptress, Drascula, DreamWeb. ScummVM's site has them. Not on M1 and OP (4 MB of flash) |
| PETKA   | Red Comrades Save the Galaxy (Петька и Василий Иванович спасают Галактику), converted on a computer first: [below](#red-comrades). Not on M1 and OP |

> The Curse of Monkey Island runs in its own 640x480, videos included. Sierra's SCI2 and later games (King's Quest VII, Gabriel Knight, Space Quest 6, the full Quest for Glory IV and Police Quest IV) are not built.

### Red Comrades

The PC game is 16-bit colour and reads whole animations into memory, so its data is converted
once on a computer: 8 bits with a palette per scene, smaller animations, ADPCM sound, videos
at 12 frames per second. The source is the Russian release on three CDs (archives, images or
folders):

```bash
brew install ffmpeg sevenzip unshield
tools/petka/convert.sh petka1 CD1.rar CD2.rar CD3.rar
```

Copy the folder it makes (about 570 MB) to the card as `/quest/petka1`. The original files are
not played. Every room has been opened on an M2; the game has not been played through on one yet.
`tools/petka/host/play.py petka1 WORK_DIR` lets the engine play itself on a computer: it goes to every room,
clicks on all it finds and reports what hangs, crashes or is drawn wrong.
`tools/petka/host/m33/board.py petka1 WORK_DIR` then does the same on an emulated Cortex-M33 (QEMU)
with the board's heap, stack and file system, and estimates the frame times.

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
| `OP`  | Olimex PICO-PC + Pico 2 | HDMI, VGA | HDMI, PWM |
| `OL`  | Olimex RP2350pc | HDMI | HDMI, ES8311 |
| `AF`  | Adafruit Fruit Jam | HDMI | HDMI, TLV320 |
| `PB`  | see `frank-sdk/docs/boards/` | HDMI, VGA, composite (one pin) | the board's |

Only the M2's HDMI image is tested on hardware; the others are built.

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
- **Menus**: 640x480 in the same SRAM. Over a game its buffers and screen are put aside in
  the PSRAM and come back when the menu closes.
- **Sound**: mixed at 22050 Hz (or 44100, a setting) and filtered up to 44.1 kHz, out
  through HDMI (data islands), the board's I2S DAC or codec, or PWM.
- **Memory**: every allocation a game makes goes to its own PSRAM heap (6.7 MB), which is
  made anew when the game ends: the next game starts on a clean heap, without a reboot.

## Features

- A game list with each game's facts and the scene it was last left at
- **F12**: the menu over the paused game: save and load in nine slots with pictures, the
  settings, the game list. **F11**: straight to the list; Esc goes back to the game, another
  game starts instead (Ctrl+Alt+Del leaves for the list)
- CRT looks (scanlines, aperture grille; HDMI on the HSTX boards), full-height 4:3 picture
- A game can start by itself at power-on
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
3. Copy each game's data files into a subdirectory of `quest/`. Any name will do; a game's saves are named after its folder.
4. Insert the SD card and power on the device.

### Game directory names

A folder with one of the names below is taken for that game at once. Any other is looked at with ScummVM's own detectors, which know most releases, demos and translations by their files: once for each new folder, and what was found is kept in `quest/frank-quest.lst` (delete it to have all of them looked at again). Prefer another name for an unusual release: the detectors know its version, the table assumes the usual one. Names are case-insensitive.

The tables ScummVM's engines need besides the games' files (`kyra.dat`, `queen.tbl`, `lure.dat`, `drascula.dat`) are built in. Not on M1 and OP: their 4 MB of flash have no room for these tables and the five freeware engines, so Kyrandia needs its `kyra.dat` in the game's folder there. A Mac's `._` files on the card are ignored.

#### SCUMM (LucasArts)

| Directory     | Game                                          | Notes |
|---------------|-----------------------------------------------|-------|
| `mi1`         | Monkey Island (VGA floppy)                  | needs `000.LFL` |
| `mi1ega`      | Monkey Island (EGA floppy)                  | needs `000.LFL` |
| `loom`        | Loom (VGA)                                    | needs `000.LFL` |
| `mi1cd` or `monkey` | Monkey Island (CD talkie)             | needs `monkey.000` |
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
        ├── GEMCUT.PAK
        └── ...
```

### Boot flow

1. **Welcome screen.** Any key skips it (Settings > System > Welcome screen turns it off).
2. **Game list.** Every game found under `/quest`, its engine beside it. Up/Down, Page
   Up/Down, Home/End, the first letter of a name or the mouse to choose, **Enter** or a click to
   play, **F12** for the settings. The game played last is selected at power-on.
3. **Game.** The chosen ScummVM engine runs; **F11** shows the list over it (Esc returns to the game).

### In-game

| Key                  | Action |
|----------------------|--------|
| Cursor keys / mouse  | Game input (engine-specific) |
| Esc                  | Skip dialogue / cutscene |
| F12                  | Menu: resume, save, load, settings, game list |
| F11                  | Game list over the paused game: Esc returns, Enter on another game switches |
| Ctrl+Alt+Del         | Leave the game for the game list |

Gamepad: the d-pad or the left stick moves the pointer, A is the left button, B the right
one, Start is Esc, Select opens the menu, Y is `.` (skip a line), X is Enter, LB is F9
and RB F5 (SCUMM's own menu).

### Settings (F12)

| Page     | Settings |
|----------|----------|
| Picture  | CRT effect, scanline strength, full height, frame counter |
| Sound    | Output (Auto, HDMI, I2S DAC, PWM, speaker, headphones, HAT), volume, music, effects, speech, mixer rate |
| Game     | Subtitles, text speed |
| Controls | Mouse speed, gamepad pointer speed |
| System   | CPU, PSRAM and flash clocks (from the next start; clocks that fail fall back by themselves), welcome screen, start at boot, restart, clocks, memory and version |

They are kept in `/quest/frank-quest.ini`. The pictures of the list and the slots are
`/quest/saves/*.pic`; deleting them does no harm.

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
./build.sh M1 hid                  # any board: M1 M2 NA NB FZ FN Z0 OP AF OL PB
./build.sh M2 -DFQ_MHZ=378         # 378 MHz instead of 504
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
- A monitor that shows nothing with HDMI sound: hold **DEL** at power-on. The picture becomes plain DVI and the sound moves to the board's DAC, saved for later boots; Settings > Sound > Output brings HDMI sound back.
- Try 378 MHz: Settings > System > CPU clock, or `./build.sh M2 hid -DFQ_MHZ=378`.

### USB keyboard / mouse not detected

- Use a release (`hid`) build: on M1/M2/OP/Z0 the native USB port is either the console
  (bench builds) or the USB host (release builds), never both. PS/2 works in both.

### A game doesn't appear in the selector

- The game's files go right into its folder under `quest/`, not into a folder in that folder.
- ScummVM's detectors have to know the release. With one of the names in [Game directory names](#game-directory-names) it is started without them.

### A game has no speech or effects

- Copies packed for ScummVM on a computer often have their sound recompressed (`.fla`, `.ogg`, `.mp3`, `.sof`, `.so3`): not played here. Use the files of the original disc.

### "The game stopped"

- The engine gave up; the page says why, usually a file that is missing or damaged. Any key restarts to the list.
- A bench build's console logs each scanned directory (`~C ls /quest~` lists the folder).

### Slow boot or game scan

- A new folder takes a second or so, once.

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
| Inter (the menus' text, Red Comrades' subtitles) | `fonts/Inter*.ttf`, `src/ui/fonts/`, `src/engines/petka/font_data.h` | SIL OFL 1.1 ([fonts/OFL.txt](fonts/OFL.txt)) |
| Risque (the logo)                    | `fonts/Risque-Regular.ttf`, `src/ui/fonts/logo_masks.h` | SIL OFL 1.1 ([fonts/OFL-Risque.txt](fonts/OFL-Risque.txt)) |
| 6x8 font (frank-msx)                 | `src/ui/font6x8.c`            | GPL-3.0-or-later |

## Acknowledgments

| Project | Author(s) | License | Used for |
|---------|-----------|---------|----------|
| [Cabal](https://github.com/project-cabal/cabal) | Project Cabal contributors | GPL-2.0-or-later | Engine code (AGI, SCI, SCUMM, GOB, KYRA, SKY, QUEEN, LURE, DRASCULA, DREAMWEB) and ScummVM common runtime |
| [ScummVM](https://www.scummvm.org/) | The ScummVM team | GPL-2.0-or-later | Upstream of Cabal: adventure-game engines, common runtime, GUI; the engines' data tables (`dists/engine-data`, from 1.9.0); the PETKA engine (from 2.5.1) |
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
