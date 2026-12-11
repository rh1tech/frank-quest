/*
 * FRANK Quest - ScummVM adventure games for RP2350, on frank-sdk.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The boot: frank-sdk's platform (clocks, PSRAM, the heap, the console,
 * recovery) is up before main(); then the picture (its interrupt and the
 * sound mix on core 1), the welcome screen with the boot log, the input,
 * the SD card, the settings, the sound; then the game list
 * (frank_quest_run, src/frank_quest_main.cpp), for ever.
 *
 * SD card: one folder per game under /quest (see README.md), the saves in
 * /quest/saves, the settings in /quest/frank-quest.ini.
 */

#include <stdio.h>
#include <string.h>

extern "C" {
#include "ff.h"
#include "fq_platform.h"
#include "frank/audio.h"
#include "frank/platform.h"
#include "frank/psram.h"
#include "frank/storage.h"
#include "frank/video.h"
#include "fui.h"
#include "hardware/clocks.h"
#include "pico/multicore.h"
#include "pico/stdio/driver.h"
#include "pico/stdlib.h"
}

#include "frank_quest_fs.h"

extern "C" void frank_quest_run(void);

/* ---- the console's output from core 1 ----
 * The mixer runs on core 1, and the sound code it calls logs now and then
 * (ScummVM's warning(), debug()). The USB console is TinyUSB, which must
 * never be entered from core 1: it toggles the USB interrupt on the calling
 * core, and the HDMI scan-out's DMA lost its chain for good (frank-sdk
 * docs/gotchas: the video IRQ owns core 1). So the console driver's output
 * is taken over: core 1's characters go into a ring, core 0 sends them on
 * from fq_service. One writer (core 1), one reader (core 0). */
extern "C" {
extern stdio_driver_t stdio_usb __attribute__((weak));
extern stdio_driver_t stdio_uart __attribute__((weak));
}
static stdio_driver_t *s_con;
static void (*s_con_out)(const char *buf, int len);
static void (*s_con_flush)(void);
#define CON_RING 2048
static char s_ring[CON_RING];
static volatile uint32_t s_ring_w, s_ring_r;

static void con_out(const char *buf, int len) {
    if (get_core_num() == 0) {
        s_con_out(buf, len);
        return;
    }
    uint32_t w = s_ring_w;
    for (int i = 0; i < len && w - s_ring_r < CON_RING; i++) s_ring[w++ % CON_RING] = buf[i];
    __dmb();
    s_ring_w = w;
}

static void con_flush(void) {
    if (get_core_num() == 0 && s_con_flush) s_con_flush();
}

static void con_flush_core1(void) {
    while (s_ring_r != s_ring_w) {
        char tmp[64];
        int n = 0;
        uint32_t r = s_ring_r;
        while (r != s_ring_w && n < (int)sizeof(tmp)) tmp[n++] = s_ring[r++ % CON_RING];
        s_con_out(tmp, n);
        __dmb();
        s_ring_r = r;
    }
}

static void con_take_over(void) {
    s_con = &stdio_usb ? &stdio_usb : &stdio_uart ? &stdio_uart : nullptr;
    if (!s_con || !s_con->out_chars) return;
    s_con_out = s_con->out_chars;
    s_con_flush = s_con->out_flush;
    s_con->out_chars = con_out;
    if (s_con_flush) s_con->out_flush = con_flush;
}

/* the watchdog, the stall watcher, the console: from every wait and every
 * pass of the input (fq_input_poll) */
extern "C" void fq_service(void) {
    static bool busy;
    if (busy) return;   /* a console command (shot) is running */
    busy = true;
    if (s_con_out) con_flush_core1();
    frank_watchdog_feed();
    frank_crumb_tick();
    frank_console_poll(nullptr, nullptr);
    frank_prof_dump_if_done();
    busy = false;
}

static void cmd_tone(const char *a) {
    int s = 0;
    sscanf(a, "%d", &s);
    fq_sound_tone(s > 0 ? s : 2);
    printf("tone: 1 kHz for %d s on %s\n", s > 0 ? s : 2, fq_sound_output());
}

extern "C" void fq_osys_perf(void);
static void cmd_perf(const char *a) {
    (void)a;
    fq_osys_perf();
}

static void cmd_prof1(const char *a) {
    unsigned us = 0;
    sscanf(a, "%u", &us);
    frank_prof_start_core1(us ? us : 200);
}

static void cmd_fps(const char *a) {
    (void)a;
    fq_cfg.show_fps = !fq_cfg.show_fps;
    printf("fps: %s\n", fq_cfg.show_fps ? "on" : "off");
}

/* the main stack's deepest use so far ("~C stack~"): painted at boot */
extern "C" uint32_t __StackLimit[], __StackTop[];
static void paint_stack(void) {
    uint32_t *sp;
    __asm volatile("mov %0, sp" : "=r"(sp));
    for (uint32_t *p = __StackLimit; p < sp - 64; p++) *p = 0x5a5a5a5au;
}

static void cmd_stack(const char *a) {
    (void)a;
    uint32_t *p = __StackLimit;
    while (p < __StackTop && *p == 0x5a5a5a5au) p++;
    printf("stack: %u of %u bytes used\n", (unsigned)((uintptr_t)__StackTop - (uintptr_t)p),
           (unsigned)((uintptr_t)__StackTop - (uintptr_t)__StackLimit));
}

/* "~C ls PATH~": a directory of the card */
static void cmd_ls(const char *a) {
    FFDIR d;
    FILINFO fi;
    const char *path = a && *a ? a : "/quest";
    fq_fs_lock();
    if (f_opendir(&d, path) != FR_OK) {
        fq_fs_unlock();
        printf("ls: cannot open %s\n", path);
        return;
    }
    int n = 0;
    while (f_readdir(&d, &fi) == FR_OK && fi.fname[0]) {
        printf("  %s%s %lu\n", fi.fname, (fi.fattrib & AM_DIR) ? "/" : "", (unsigned long)fi.fsize);
        if (++n % 16 == 0) frank_watchdog_feed();
    }
    f_closedir(&d);
    fq_fs_unlock();
    printf("ls: %d entries\n", n);
}

static void mount_sd(void) {
    if (frank_sd_mount() == FR_OK && cabal_fs_init() == CABAL_FS_OK) return;
    fui_log_err("No SD card.\n");
    fui_log("Insert a FAT32 or exFAT card with the games in /quest...\n");
    for (;;) {
        for (int i = 0; i < 100; i++) {
            fq_service();
            sleep_ms(10);
        }
        if (frank_sd_mount() == FR_OK && cabal_fs_init() == CABAL_FS_OK) break;
    }
    fui_log("SD card mounted.\n");
}

int main(void) {
    paint_stack();
    frank_init("frank-quest", FQ_VERSION);
    con_take_over();   /* before core 1 runs anything that may log */
    frank_console_add("tone", cmd_tone, "[seconds]: a 1 kHz test tone");
    frank_console_add("fps", cmd_fps, "the frame counter on or off");
    frank_console_add("perf", cmd_perf, "frames a second, core 0's idle time, the mixer's load");
    frank_console_add("stack", cmd_stack, "the main stack's deepest use");
    frank_console_add("prof1", cmd_prof1, "[us] sample core 1's PC: the sound mix (PROF BEGIN..PROF END)");
    frank_console_add("ls", cmd_ls, "PATH: a directory of the SD card (default /quest)");
    frank_watchdog_start(16000);

    /* the card and the settings before the picture: a clock from the
     * settings has to be set before the output starts on it */
    bool sd = frank_sd_mount() == FR_OK;
    fq_cfg_load();
    if (sd && fq_cfg_boot_clocks()) sd = frank_sd_mount() == FR_OK;   /* the SPI clock moved */
    if (sd) sd = cabal_fs_init() == CABAL_FS_OK;

    fq_video_init();
    frank_launch_core1(fq_core1_main);   /* the output's interrupt and the sound mix */
    fq_input_init();
    fq_shot_init();
    if (sd) fq_sound_init();   /* the settings' output: the welcome's footer names it */

    fui_welcome();
    static const char board[] = FQ_BOARD_NAME;
    const char *paren = strstr(board, " (");
    fui_log_hi("frank-quest %s on %.*s\n", FQ_VERSION, paren ? (int)(paren - board) : (int)strlen(board), board);
    fui_log("CPU %lu MHz, PSRAM %u KB, video %s\n", (unsigned long)(clock_get_hz(clk_sys) / 1000000),
            (unsigned)(frank_psram_size() >> 10), frank_video_backend());

    if (!sd) {
        mount_sd();
        fq_cfg_load();
        fq_sound_init();
    }
    fui_log("SD card: %s\n", frank_sd_driver());
    fui_log("Sound: %s, mixer %d Hz on core 1\n", fq_sound_output(), fq_sound_rate());
    frank_heap_report();
    fui_log_hi("F11: game list   F12: settings\n");
    fui_welcome_hold(fq_cfg.skip_welcome ? 0 : 2500);

    frank_quest_run();
    return 0;
}
