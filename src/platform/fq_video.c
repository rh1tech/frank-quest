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
 *
 * The menus are 640x480 in the same memory (fq_block, fq_heap.c), the
 * output switched between the two pictures through a black palette.
 */

#include <string.h>

#include "fq_platform.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

#define W FRANK_VIDEO_W
#define H FRANK_VIDEO_H

#define fb0 fq_block
#define fb1 (fq_block + W * H)
static uint8_t *volatile front = fb0;
static uint8_t *volatile pending;          /* the buffer to show at the next vblank */
static volatile uint32_t frames;

static uint8_t pal_staged[768];            /* the next palette */
static uint8_t pal_shown[768];             /* the palette on screen */
static bool pal_dirty;

static volatile bool ui_on;
static volatile bool big;                  /* a 640x480 game */
static volatile int32_t beam;              /* the row last asked for */
static const uint8_t *ui_rgb;              /* the menus' colours (ui_hal_quest.c keeps them) */
static int16_t row_of[H];                  /* a screen row's row of the buffer */
static int game_y0 = 20, game_h = 200;
static bool crt_ok;

/* An output without 640x480 (the one-pin composite: 320x240) shows the menus
 * halved: core 1 makes each row from two of theirs ahead of the interrupt,
 * the brightest of each 2x2, so thin light text stays (frank-prince's) */
#if FRANK_VIDEO_OUT_CVBS
#define UI_HALF 1
#define RING 16
static volatile bool ui_half;
static uint8_t ui_lum[256];
static uint8_t ring[RING][W] __attribute__((aligned(4)));
static volatile int32_t ring_row[RING];
static volatile int32_t last_row = -1;
#else
#define UI_HALF 0
#endif

static const uint8_t *__not_in_flash_func(on_row)(uint32_t row) {
    beam = (int32_t)row;
    if (ui_on || big) {
#if UI_HALF
        if (ui_half) {
            last_row = (int32_t)row;
            return ring_row[row % RING] == (int32_t)row ? ring[row % RING] : NULL;
        }
#endif
        return row < FQ_UI_H ? fq_block + row * FQ_UI_W : NULL;
    }
    return row < H ? front + row_of[row] * W : NULL;
}

static void __not_in_flash_func(on_vsync)(void) {
    frames++;
#if UI_HALF
    last_row = -1;
#endif
    uint8_t *p = pending;
    if (p) {
        front = p;
        pending = NULL;
    }
}

void fq_video_init(void) {
    memset(fq_block, 0, 2 * W * H);
    for (int y = 0; y < H; y++) row_of[y] = (int16_t)y;
#if UI_HALF
    for (int k = 0; k < RING; k++) ring_row[k] = -1;
#endif
    frank_video_init();
    frank_video_set_row_callback(on_row);
    frank_video_set_vsync_callback(on_vsync);
    crt_ok = frank_video_set_crt(FRANK_CRT_SCANLINES, 5) && frank_video_set_crt(FRANK_CRT_OFF, 5);
}

#if UI_HALF
static void __not_in_flash_func(half_rows)(void) {
    for (int k = 0; k < RING - 1; k++) {
        const int row = (int)((last_row + 1 + k) % H), s = row % RING;
        if (ring_row[s] == row) continue;
        ring_row[s] = -1;
        __dmb();
        const uint8_t *a = fq_block + 2 * row * FQ_UI_W, *b = a + FQ_UI_W;
        uint8_t *d = ring[s];
        for (int x = 0; x < W; x++, a += 2, b += 2) {
            uint8_t p = a[0], r = b[0];
            if (ui_lum[a[1]] > ui_lum[p]) p = a[1];
            if (ui_lum[b[1]] > ui_lum[r]) r = b[1];
            d[x] = ui_lum[r] > ui_lum[p] ? r : p;
        }
        __dmb();
        ring_row[s] = row;
    }
    /* the menus draw on their screen all the time: a row not on its way out
     * is made again the next time round */
    for (int s = 0; s < RING; s++) {
        const int32_t d = ring_row[s] - last_row;
        if (ring_row[s] >= 0 && (d < 0 || d >= RING)) ring_row[s] = -1;
    }
}
#endif

static void __not_in_flash_func(core1_idle)(void) {
#if UI_HALF
    if ((ui_on || big) && ui_half) half_rows();
#endif
    fq_sound_core1();
}

void __not_in_flash_func(fq_core1_main)(void) {
    frank_prof_core1_init();   /* "~C prof1~" samples this core */
    frank_video_run(core1_idle);
}

uint8_t *fq_video_front(void) { return big ? fq_block : front; }

/* waits for a flip still pending: until it happens both buffers are taken */
uint8_t *fq_video_back(void) {
    fq_video_wait_flip();
    return front == fb0 ? fb1 : fb0;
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

/* ---- the game's rows, the CRT look ---- */

static void rows_apply(void) {
    const bool full = fq_cfg.full_height && game_h > 0 && game_h < H && game_y0 >= 0 && game_y0 + game_h <= H;
    for (int y = 0; y < H; y++) row_of[y] = (int16_t)(full ? game_y0 + y * game_h / H : y);
}

void fq_video_game_rows(int y0, int h) {
    game_y0 = y0;
    game_h = h;
    rows_apply();
}

bool fq_video_crt_available(void) { return crt_ok; }

void fq_video_apply_cfg(void) {
    rows_apply();
    if (!crt_ok) return;
    frank_video_set_crt(fq_cfg.crt, fq_cfg.crt_strength);
    /* its tables from the colours shown now */
    if (fq_cfg.crt) frank_video_set_palette(ui_on && ui_rgb ? ui_rgb : pal_shown, 3);
}

/* ---- the menus' 640x480 ---- */

bool fq_video_ui_on(void) { return ui_on; }

/* the output to 640x480 (on) or back, through a black palette: the frame of
 * the change shows the other mode's rows */
static bool hires(bool on, volatile bool *flag) {
    fq_video_wait_flip();
    static const uint8_t black[256 * 3];
    frank_video_set_palette(black, 3);
    fq_video_wait_vsync();
    fq_video_wait_vsync();
    if (flag == &ui_on ? big : ui_on) {   /* 640x480 already */
        *flag = on;
        if (!on) pal_dirty = true;
        return true;
    }
    const bool half = on && !frank_video_set_mode(FQ_UI_W, FQ_UI_H);
    if ((half || !on) && !frank_video_set_mode(W, H)) return false;
#if UI_HALF
    ui_half = half;
    for (int k = 0; k < RING; k++) ring_row[k] = -1;
#else
    if (half) return false;
#endif
    *flag = on;
    fq_video_wait_vsync();
    if (!on) pal_dirty = true;   /* the game's colours with its next flip */
    return true;
}

bool fq_video_ui(bool on) { return on == ui_on || hires(on, &ui_on); }

/* ---- 640x480 games ---- */

bool fq_video_is_big(void) { return big; }

bool fq_video_big(bool on) {
    if (on == big) return true;
    if (!hires(on, &big)) return false;
    front = fb0;
    pending = NULL;
    pal_dirty = true;
    return true;
}

/* A copy out of PSRAM runs two to four times as fast as the beam: started
 * while the beam is above the rows, or three quarters down them, it never
 * meets it */
void fq_video_big_wait(int y0, int y1) {
    const uint32_t t0 = time_us_32();
    for (;;) {
        const int b = (int)beam;
        if (b + 2 < y0 || b >= y1 - (y1 - y0) / 4 - 1 || time_us_32() - t0 > 20000) return;
        tight_loop_contents();
    }
}

#if UI_HALF
static void lum_from(const uint8_t *p) {
    for (int i = 0; i < 256; i++) ui_lum[i] = (uint8_t)((p[i * 3] * 77 + p[i * 3 + 1] * 150 + p[i * 3 + 2] * 29) >> 8);
}
#endif

void fq_video_big_palette(void) {
    if (!pal_dirty || !big || ui_on) return;
    pal_dirty = false;
    memcpy(pal_shown, pal_staged, sizeof(pal_shown));
#if UI_HALF
    lum_from(pal_shown);
#endif
    frank_video_set_palette(pal_shown, 3);
}

void fq_video_ui_palette(const uint8_t *p) {
    ui_rgb = p;
#if UI_HALF
    lum_from(p);
#endif
    frank_video_set_palette(p, 3);
}

#if FQ_BLOCK_SPARE
/* PIO HDMI's 640x480 tables: the block past the menus' screen */
void *frank_video_hires_memory(size_t n) {
    return n <= FQ_BLOCK_SPARE ? fq_block + FQ_UI_W * FQ_UI_H : NULL;
}
#endif
