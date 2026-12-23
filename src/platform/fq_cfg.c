/*
 * FRANK Quest - the settings: plain key=value lines in /quest/frank-quest.ini
 * (frank-idtech1's frank-idtech1.ini).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * A clock that does not work must not lock the board out: before booting
 * with a clock other than the build's, the file is marked "clock_try=1"; the
 * launcher clears the mark once it is up. A boot that crashes or hangs
 * before then comes back with the mark still set, and the clock goes back to
 * the build's.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ff.h"
#include "fq_platform.h"
#include "frank_quest_fs.h"
#include "frank/audio.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "hardware/clocks.h"
#include "hardware/vreg.h"
#include "pico/stdlib.h"

#define INI_PATH "0:/quest/frank-quest.ini"

fq_cfg_t fq_cfg;
static bool clock_try;
static bool guard_armed;

const char *const fq_audio_names[FQ_AUDIO_COUNT] = {"auto", "hdmi", "i2s", "pwm", "speaker", "headphones", "hat"};

static const char *const crt_names[3] = {"off", "scanlines", "grille"};

/* the clocks this output takes: PIO HDMI, DVI (murm) and composite 504 MHz
 * only; 378 is the lowest there is */
int fq_cfg_fit_cpu(int mhz) {
#if FQ_CPU_FIXED
    (void)mhz;
    return FRANK_CPU_MHZ;
#else
    return mhz == 378 ? 378 : 504;
#endif
}

void fq_cfg_default_clocks(void) {
    fq_cfg.cpu_mhz = FRANK_CPU_MHZ;
    fq_cfg.psram_mhz = FRANK_PSRAM_MHZ;
    fq_cfg.flash_mhz = FRANK_FLASH_MHZ;
}

static void defaults(void) {
    memset(&fq_cfg, 0, sizeof(fq_cfg));
    fq_cfg.audio = FQ_AUDIO_AUTO;
    fq_cfg.volume = 16;
    fq_cfg.music = 192;
    fq_cfg.sfx = 192;
    fq_cfg.speech = 192;
    fq_cfg.subtitles = 1;
    fq_cfg.talkspeed = 60;
    fq_cfg.mouse_speed = 5;
    fq_cfg.pad_speed = 5;
    fq_cfg.mix_rate = 22050;
    fq_cfg.crt_strength = 5;
    fq_cfg_default_clocks();
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void fq_cfg_load(void) {
    defaults();
    clock_try = false;
    FIL f;
    fq_fs_lock();
    if (f_open(&f, INI_PATH, FA_READ) != FR_OK) {
        fq_fs_unlock();
        return;
    }
    char line[96];
    while (f_gets(line, sizeof(line), &f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *v = eq + 1;
        v[strcspn(v, "\r\n")] = 0;
        const int n = atoi(v);
        if (!strcmp(line, "audio")) {
            for (int k = 0; k < FQ_AUDIO_COUNT; k++)
                if (!strcmp(v, fq_audio_names[k])) fq_cfg.audio = k;
        } else if (!strcmp(line, "volume")) fq_cfg.volume = clampi(n, 0, 16);
        else if (!strcmp(line, "music")) fq_cfg.music = clampi(n, 0, 255);
        else if (!strcmp(line, "sfx")) fq_cfg.sfx = clampi(n, 0, 255);
        else if (!strcmp(line, "speech")) fq_cfg.speech = clampi(n, 0, 255);
        else if (!strcmp(line, "subtitles")) fq_cfg.subtitles = n != 0;
        else if (!strcmp(line, "talkspeed")) fq_cfg.talkspeed = clampi(n, 0, 255);
        else if (!strcmp(line, "mouse_speed")) fq_cfg.mouse_speed = clampi(n, 1, 10);
        else if (!strcmp(line, "pad_speed")) fq_cfg.pad_speed = clampi(n, 1, 10);
        else if (!strcmp(line, "show_fps")) fq_cfg.show_fps = n != 0;
        else if (!strcmp(line, "mix_rate")) fq_cfg.mix_rate = n == 44100 ? 44100 : 22050;
        else if (!strcmp(line, "cpu_mhz")) fq_cfg.cpu_mhz = fq_cfg_fit_cpu(n);
        else if (!strcmp(line, "psram_mhz")) fq_cfg.psram_mhz = clampi(n, 66, FRANK_PSRAM_MHZ);
        else if (!strcmp(line, "flash_mhz")) fq_cfg.flash_mhz = clampi(n, 66, FRANK_FLASH_MHZ);
        else if (!strcmp(line, "crt")) {
            for (int k = 0; k < 3; k++)
                if (!strcmp(v, crt_names[k])) fq_cfg.crt = k;
        } else if (!strcmp(line, "crt_strength")) fq_cfg.crt_strength = clampi(n, 0, 10);
        else if (!strcmp(line, "full_height")) fq_cfg.full_height = n != 0;
        else if (!strcmp(line, "autostart")) snprintf(fq_cfg.autostart, sizeof(fq_cfg.autostart), "%s", v);
        else if (!strcmp(line, "skip_welcome")) fq_cfg.skip_welcome = n != 0;
        else if (!strcmp(line, "last_game")) snprintf(fq_cfg.last_game, sizeof(fq_cfg.last_game), "%s", v);
        else if (!strcmp(line, "clock_try")) clock_try = n != 0;
    }
    f_close(&f);
    fq_fs_unlock();
}

static bool write(bool try_mark) {
    FIL f;
    fq_fs_lock();
    if (f_open(&f, INI_PATH, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) {
        fq_fs_unlock();
        return false;
    }
    f_printf(&f,
             "audio=%s\nvolume=%d\nmusic=%d\nsfx=%d\nspeech=%d\nsubtitles=%d\ntalkspeed=%d\n"
             "mouse_speed=%d\npad_speed=%d\nshow_fps=%d\nmix_rate=%d\ncpu_mhz=%d\nskip_welcome=%d\n"
             "psram_mhz=%d\nflash_mhz=%d\ncrt=%s\ncrt_strength=%d\nfull_height=%d\nautostart=%s\n"
             "last_game=%s\nclock_try=%d\n",
             fq_audio_names[fq_cfg.audio < FQ_AUDIO_COUNT ? fq_cfg.audio : 0], fq_cfg.volume, fq_cfg.music,
             fq_cfg.sfx, fq_cfg.speech, fq_cfg.subtitles, fq_cfg.talkspeed, fq_cfg.mouse_speed, fq_cfg.pad_speed,
             fq_cfg.show_fps, fq_cfg.mix_rate, fq_cfg.cpu_mhz, fq_cfg.skip_welcome, fq_cfg.psram_mhz, fq_cfg.flash_mhz,
             crt_names[clampi(fq_cfg.crt, 0, 2)], fq_cfg.crt_strength, fq_cfg.full_height, fq_cfg.autostart, fq_cfg.last_game,
             try_mark ? 1 : 0);
    const bool ok = f_close(&f) == FR_OK;
    fq_fs_unlock();
    return ok;
}

bool fq_cfg_save(void) {
    if (guard_armed) {   /* the launcher is up: the clock works */
        guard_armed = false;
        frank_watchdog_start(16000);
    }
    return write(false);
}

/* DEL held at power-on (frank-sdk forced DVI): the sound on the board's
 * output and the default clocks from the next start, saved, so the next
 * boots start in DVI too */
void fq_cfg_dvi_check(void) {
    static bool done;
    if (done || !frank_video_dvi_forced()) return;
    done = true;
    if (fq_cfg.audio == FQ_AUDIO_AUTO || fq_cfg.audio == FQ_AUDIO_HDMI) {
        fq_cfg.audio = frank_audio_available(FRANK_AUDIO_I2S) ? FQ_AUDIO_I2S : FQ_AUDIO_PWM;
        fq_sound_switch(fq_cfg.audio);
    }
    fq_cfg_default_clocks();
    printf("DEL at power-on: DVI, the sound to %s, the default clocks: %s\n", frank_audio_name(),
           fq_cfg_save() ? "saved" : "NOT saved");
}

bool fq_cfg_boot_clocks(void) {
    const bool custom = fq_cfg.cpu_mhz != FRANK_CPU_MHZ || fq_cfg.psram_mhz != FRANK_PSRAM_MHZ ||
                        fq_cfg.flash_mhz != FRANK_FLASH_MHZ;
    if (custom && clock_try) {
        printf("cfg: the last boot at %d / %d / %d MHz did not reach the list: back to the build's clocks\n",
               fq_cfg.cpu_mhz, fq_cfg.psram_mhz, fq_cfg.flash_mhz);
        fq_cfg_default_clocks();
        write(false);
        return false;
    }
    if (!custom) {
        if (clock_try) write(false);
        return false;
    }
    write(true);
    guard_armed = true;
    frank_watchdog_start(8000);
    const unsigned v = fq_cfg.cpu_mhz >= 504 ? VREG_VOLTAGE_1_65 : VREG_VOLTAGE_1_50;
    int rx = -1;
#ifdef FRANK_FLASH_RXDELAY   /* the board file's read delay at its own clocks, the rule's at any other */
    if (fq_cfg.cpu_mhz == FRANK_BOARD_CPU_MHZ && fq_cfg.flash_mhz == FRANK_FLASH_MHZ) rx = FRANK_FLASH_RXDELAY;
#endif
    frank_clocks_apply((unsigned)fq_cfg.cpu_mhz, v, (unsigned)fq_cfg.flash_mhz, rx);
    frank_console_reclock();
    frank_psram_retime((unsigned)fq_cfg.psram_mhz);
    printf("cfg: %d / %d / %d MHz (CPU, PSRAM and flash at most)\n", fq_cfg.cpu_mhz, fq_cfg.psram_mhz, fq_cfg.flash_mhz);
    return true;
}
