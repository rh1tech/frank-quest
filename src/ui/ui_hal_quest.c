/*
 * FRANK Quest — the menus' machine (src/ui/ui_hal.h) on the board: the
 * 640x480 screen in fq_block, frank-sdk's PSRAM heap, keyboards, every pad,
 * and the mouse the games are played with: moving it up and down or its
 * wheel moves the choice, its left button chooses, the right one goes back.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stdlib.h>
#include <string.h>

#include "fq_platform.h"
#include "frank/input.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "pico/stdlib.h"
#include "ui_core.h"

uint8_t *ui_hal_fb(void) { return fq_block; }

void ui_hal_wait_vblank(void) {
    fq_service();   /* a menu's loop is the main loop while it is shown */
    fq_video_wait_vsync();
}

static uint8_t pal[256 * 3] UI_PSRAM_BSS;
const uint8_t *ui_hal_shown_palette(void) { return pal; }

void ui_hal_palette(const uint32_t *rgb) {
    for (int i = 0; i < 256; i++) {
        pal[i * 3] = (uint8_t)(rgb[i] >> 16);
        pal[i * 3 + 1] = (uint8_t)(rgb[i] >> 8);
        pal[i * 3 + 2] = (uint8_t)rgb[i];
    }
    fq_video_ui_palette(pal);
}

uint32_t ui_hal_quantize(uint32_t c) {
    const bool pio = !strcmp(frank_video_backend(), "pio");
    uint32_t out = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
        int v = (c >> sh) & 255;
        v = pio ? ui_balanced_level(v) : (v >> 3) * 255 / 31;
        out |= (uint32_t)v << sh;
    }
    return out;
}

void *ui_hal_alloc(size_t n) { return fq_persist_malloc(n); }

void ui_hal_audio(const int16_t *s, int n) {   /* the menus are silent */
    (void)s, (void)n;
}

uint32_t ui_hal_ms(void) { return to_ms_since_boot(get_absolute_time()); }

/* ---- buttons ---- */

#define KEY_A 0x04
#define KEY_X 0x1B
#define KEY_Z 0x1D
#define KEY_ENTER 0x28
#define KEY_ESC 0x29
#define KEY_BACKSPACE 0x2A
#define KEY_TAB 0x2B
#define KEY_SPACE 0x2C
#define KEY_F12 0x45
#define KEY_PGUP 0x4B
#define KEY_PGDN 0x4E
#define KEY_RIGHT 0x4F
#define KEY_LEFT 0x50
#define KEY_DOWN 0x51
#define KEY_UP 0x52
#define KEY_KP_ENTER 0x58

/* the device a button was last pressed on: 0 none yet, 1 a pad, 2 a keyboard */
static int last_dev;

bool ui_hal_text_crisp(void) {
    return !strcmp(frank_video_backend(), "composite") || !strcmp(frank_video_backend(), "cvbs");
}

bool ui_hal_shadow(void) {
#if FRANK_VIDEO_OUT_VGA
    return false;
#else
    return !ui_hal_text_crisp();
#endif
}

bool ui_hal_kbd_hints(void) {
    if (last_dev) return last_dev == 2;
    return frank_input_keyboard() != FRANK_KBD_NONE;
}

#define KEY_F11 0x44
#define MOUSE_STEP 22   /* mouse counts a row */

uint32_t ui_hal_buttons(void) {
    fq_input_poll();
    fq_cfg_dvi_check();   /* DEL at power-on: the defaults back, saved */
    const uint32_t p = fq_input_pads();
    uint32_t b = 0, k = 0;   /* k: what the keyboard gives */
    if (fq_input_held(KEY_UP)) k |= UI_BTN_UP;
    if (fq_input_held(KEY_DOWN)) k |= UI_BTN_DOWN;
    if (fq_input_held(KEY_LEFT)) k |= UI_BTN_LEFT;
    if (fq_input_held(KEY_RIGHT)) k |= UI_BTN_RIGHT;
    if (fq_input_held(KEY_ENTER) || fq_input_held(KEY_KP_ENTER)) k |= UI_BTN_A;
    if (fq_input_held(KEY_ESC) || fq_input_held(KEY_F11) || fq_input_held(KEY_BACKSPACE)) k |= UI_BTN_B;
    if (fq_input_held(KEY_TAB)) k |= UI_BTN_SELECT;
    if (fq_input_held(KEY_PGUP)) k |= UI_BTN_L;
    if (fq_input_held(KEY_PGDN)) k |= UI_BTN_R;
    if (fq_input_held(KEY_F12)) k |= UI_BTN_MENU;
    if (p & FRANK_PAD_UP) b |= UI_BTN_UP;
    if (p & FRANK_PAD_DOWN) b |= UI_BTN_DOWN;
    if (p & FRANK_PAD_LEFT) b |= UI_BTN_LEFT;
    if (p & FRANK_PAD_RIGHT) b |= UI_BTN_RIGHT;
    /* an Xbox pad's layout, as the games use the pads: A (south) chooses, B goes back */
    if (p & (FRANK_PAD_SOUTH | FRANK_PAD_R2)) b |= UI_BTN_A;
    if (p & FRANK_PAD_EAST) b |= UI_BTN_B;
    if (p & FRANK_PAD_START) b |= UI_BTN_START;
    if (p & FRANK_PAD_SELECT) b |= UI_BTN_SELECT;
    if (p & FRANK_PAD_L1) b |= UI_BTN_L;
    if (p & FRANK_PAD_R1) b |= UI_BTN_R;
    if (p & (FRANK_PAD_SELECT | FRANK_PAD_HOME)) b |= UI_BTN_MENU;   /* Back: the menu, as in the game */
    /* the mouse: a row's worth of it is one press, let go in the next frame */
    static int travel;
    static bool pressed;
    int dy, wheel;
    uint8_t mb;
    fq_input_menu_mouse(&dy, &wheel, &mb);
    travel += dy - wheel * MOUSE_STEP;
    if (travel > 6 * MOUSE_STEP) travel = 6 * MOUSE_STEP;
    if (travel < -6 * MOUSE_STEP) travel = -6 * MOUSE_STEP;
    if (pressed) pressed = false;
    else if (travel >= MOUSE_STEP) k |= UI_BTN_DOWN, travel -= MOUSE_STEP, pressed = true;
    else if (travel <= -MOUSE_STEP) k |= UI_BTN_UP, travel += MOUSE_STEP, pressed = true;
    if (mb & 1) k |= UI_BTN_A;
    if (mb & 2) k |= UI_BTN_B;
    /* the hints follow the device a button was last pressed on */
    static uint32_t pads_was, k_was;
    if (p & ~pads_was) last_dev = 1;
    if (k & ~k_was) last_dev = 2;
    pads_was = p, k_was = k;
    return b | k;
}

uint32_t ui_hal_pad_raw(int dev, int port) {
    (void)dev, (void)port;
    return fq_input_pads();
}

bool ui_hal_key_held(uint8_t key) { return fq_input_held(key); }

static int key_pending;   /* a key ui_hal_char saw that was no character */

int ui_hal_key_pressed(void) {
    int k = key_pending;
    key_pending = 0;
    fq_event_t ev;
    while (!k && fq_input_next(&ev))
        if (ev.type == FQ_EV_KEYDOWN) k = ev.hid, last_dev = 2;
    return k;
}

int ui_hal_char(void) {
    fq_event_t ev;
    while (fq_input_next(&ev)) {
        if (ev.type != FQ_EV_KEYDOWN) continue;
        last_dev = 2;
        if (ev.hid >= KEY_A && ev.hid <= KEY_SPACE && ev.ascii >= 32 && ev.ascii < 127) return ev.ascii;
        key_pending = ev.hid;
    }
    return 0;
}
