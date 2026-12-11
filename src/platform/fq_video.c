/*
 * FRANK Quest - the picture, on frank-sdk's frank/video.h (HDMI, VGA or
 * composite: the build's FRANK_VIDEO_OUT).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Two 320x240 8-bit frame buffers in SRAM (frank-sdk: the row callback runs
 * in the output's interrupt and may read SRAM only; PSRAM reads would also
 * starve the scan-out). One is on screen, the other is drawn into; a flip
 * and its palette are one request, taken at the next vertical blank by the
 * vsync callback on core 1, so a frame never meets the other's colours and
 * nothing is drawn where the beam reads. The output's interrupt runs on
 * core 1, whose loop mixes the sound between the interrupts.
 */

#include <string.h>

#include "fq_platform.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

#define W FRANK_VIDEO_W
#define H FRANK_VIDEO_H

static uint8_t fb[2][W * H] __attribute__((aligned(4)));
static uint8_t *volatile front = fb[0];
static uint8_t *volatile pending;          /* the buffer to show at the next vblank */
static volatile uint32_t frames;

static uint8_t pal_staged[768];            /* the next palette */
static uint8_t pal_shown[768];             /* the palette on screen */
static bool pal_dirty;

static const uint8_t *__not_in_flash_func(on_row)(uint32_t row) {
    return row < H ? front + row * W : NULL;
}

static void __not_in_flash_func(on_vsync)(void) {
    frames++;
    uint8_t *p = pending;
    if (p) {
        front = p;
        pending = NULL;
    }
}

void fq_video_init(void) {
    memset(fb, 0, sizeof(fb));
    frank_video_init();
    frank_video_set_row_callback(on_row);
    frank_video_set_vsync_callback(on_vsync);
}

static void __not_in_flash_func(core1_idle)(void) {
    fq_sound_core1();
}

void __not_in_flash_func(fq_core1_main)(void) {
    frank_prof_core1_init();   /* "~C prof1~" samples this core */
    frank_video_run(core1_idle);
}

uint8_t *fq_video_front(void) { return front; }

/* waits for a flip still pending: until it happens both buffers are taken */
uint8_t *fq_video_back(void) {
    fq_video_wait_flip();
    return front == fb[0] ? fb[1] : fb[0];
}

void fq_video_set_palette(const uint8_t *rgb) {
    memcpy(pal_staged, rgb, sizeof(pal_staged));
    pal_dirty = true;
}

void fq_video_set_entry(uint8_t i, uint32_t rgb888) {
    pal_staged[i * 3 + 0] = (uint8_t)(rgb888 >> 16);
    pal_staged[i * 3 + 1] = (uint8_t)(rgb888 >> 8);
    pal_staged[i * 3 + 2] = (uint8_t)rgb888;
    pal_dirty = true;
}

const uint8_t *fq_video_palette(void) { return pal_shown; }

bool fq_video_flip_pending(void) { return pending != NULL; }

/* a flip asked for and not shown in 50 ms: there is no scan-out (the
 * output stopped); take it at once */
void fq_video_wait_flip(void) {
    if (!pending) return;
    const uint32_t t0 = time_us_32();
    while (pending) {
        if (time_us_32() - t0 > 50000) {
            front = pending;
            pending = NULL;
            break;
        }
        tight_loop_contents();
    }
}

void fq_video_flip(void) {
    uint8_t *next = fq_video_back();
    /* the palette first: frank-sdk shows it from the next blank, the flip
     * below happens in that same blank */
    if (pal_dirty) {
        memcpy(pal_shown, pal_staged, sizeof(pal_shown));
        frank_video_set_palette(pal_shown, 3);
        pal_dirty = false;
    }
    __dmb();
    pending = next;
}

uint32_t fq_video_frames(void) { return frames; }

void fq_video_wait_vsync(void) {
    const uint32_t f = frames, t0 = time_us_32();
    while (frames == f && time_us_32() - t0 < 50000) tight_loop_contents();
}
