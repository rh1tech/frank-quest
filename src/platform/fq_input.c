/*
 * FRANK Quest - input: USB HID keyboards, mice and gamepads, PS/2 keyboard
 * and mouse, NES/SNES pads (frank-sdk's frank_input), and keys and clicks
 * sent on the console (any build: "~C key 28 1~" holds Enter, "~C tap 28~"
 * taps it, "~C click 160 100~" clicks there; frank-carma's).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Everything becomes one queue of events in the game's pixels; keys stay
 * HID usages (the OSystem turns them into ScummVM key codes). A gamepad
 * moves the pointer (the d-pad or the left stick) and clicks: south (Xbox
 * A) is the left button, east the right one, start is Escape (skips a
 * cutscene), select the F12 menu, north '.' (skips a line), west Enter.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fq_platform.h"
#include "frank/input.h"
#include "frank/platform.h"
#include "pico/stdlib.h"

#define QLEN 128
static fq_event_t q[QLEN];
static volatile unsigned qw, qr;

static int bound_w = 320, bound_h = 200;
static int ptr_x = 160, ptr_y = 100;
static int frac_x, frac_y;               /* sub-pixel motion, 1/16 pixel */
static uint8_t buttons;                  /* held: bit 0 left, 1 right, 2 middle */
static uint8_t mods;                     /* FQ_MOD_* from the HID modifier byte */
static bool any_key;
static bool menu_on;                     /* the menus read the pads and the mouse themselves */
static uint32_t held_keys[8];
static int menu_dy, menu_wheel;
static uint8_t menu_buttons;

static void push(uint8_t type, uint8_t hid, uint16_t ascii) {
    if (qw - qr >= QLEN) return;
    fq_event_t *e = &q[qw % QLEN];
    e->type = type;
    e->hid = hid;
    e->mods = mods;
    e->ascii = ascii;
    e->x = (int16_t)ptr_x;
    e->y = (int16_t)ptr_y;
    qw++;
}

/* ---- HID usages to characters (US layout) ---- */

static const char lower[] = {
    /* 0x04 */ 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r', 's', 't',
    'u', 'v', 'w', 'x', 'y', 'z',
    /* 0x1E */ '1', '2', '3', '4', '5', '6', '7', '8', '9', '0',
    /* 0x28 */ 13, 27, 8, 9, ' ', '-', '=', '[', ']', '\\', '#', ';', '\'', '`', ',', '.', '/'};
static const char upper[] = {
    'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T',
    'U', 'V', 'W', 'X', 'Y', 'Z',
    '!', '@', '#', '$', '%', '^', '&', '*', '(', ')',
    13, 27, 8, 9, ' ', '_', '+', '{', '}', '|', '~', ':', '"', '~', '<', '>', '?'};

uint16_t fq_hid_ascii(uint8_t hid, uint8_t m) {
    if (hid >= 0x04 && hid <= 0x38) {
        const bool shift = (m & FQ_MOD_SHIFT) != 0;
        char c = shift ? upper[hid - 4] : lower[hid - 4];
        if ((m & FQ_MOD_CTRL) && c >= 'a' && c <= 'z') return (uint16_t)(c - 'a' + 1);
        return (uint16_t)(uint8_t)c;
    }
    /* the keypad */
    if (hid >= 0x59 && hid <= 0x61) return (uint16_t)('1' + hid - 0x59);
    switch (hid) {
    case 0x4C: return 127;  /* Delete */
    case 0x54: return '/';
    case 0x55: return '*';
    case 0x56: return '-';
    case 0x57: return '+';
    case 0x58: return 13;
    case 0x62: return '0';
    case 0x63: return '.';
    default: return 0;
    }
}

static void key(uint8_t hid, bool down) {
    /* the modifiers as their own keys too: ScummVM sees Shift, Ctrl, Alt */
    if (hid >= 0xE0 && hid <= 0xE7) {
        const uint8_t bit = hid == 0xE0 || hid == 0xE4 ? FQ_MOD_CTRL
                          : hid == 0xE1 || hid == 0xE5 ? FQ_MOD_SHIFT
                          : hid == 0xE2 || hid == 0xE6 ? FQ_MOD_ALT : 0;
        if (down) mods |= bit;
        else mods &= (uint8_t)~bit;
    }
    if (down) held_keys[hid >> 5] |= 1u << (hid & 31);
    else held_keys[hid >> 5] &= ~(1u << (hid & 31));
    if (down) any_key = true;
    push(down ? FQ_EV_KEYDOWN : FQ_EV_KEYUP, hid, fq_hid_ascii(hid, mods));
}

static void clamp_ptr(void) {
    if (ptr_x < 0) ptr_x = 0;
    if (ptr_y < 0) ptr_y = 0;
    if (ptr_x >= bound_w) ptr_x = bound_w - 1;
    if (ptr_y >= bound_h) ptr_y = bound_h - 1;
}

/* motion in 1/16 pixel */
static void move(int dx16, int dy16) {
    if (!dx16 && !dy16) return;
    frac_x += dx16;
    frac_y += dy16;
    const int dx = frac_x / 16, dy = frac_y / 16;
    frac_x -= dx * 16;
    frac_y -= dy * 16;
    if (!dx && !dy) return;
    const int ox = ptr_x, oy = ptr_y;
    ptr_x += dx;
    ptr_y += dy;
    clamp_ptr();
    if (ptr_x != ox || ptr_y != oy) push(FQ_EV_MOUSEMOVE, 0, 0);
}

/* the GOB engine's input latency trace reads when the last click came */
static uint32_t last_click_us;
uint32_t cabal_profile_get_last_click_time(void) { return last_click_us; }

static void set_buttons(uint8_t b) {
    if ((b & 1) && !(buttons & 1)) last_click_us = time_us_32();
    static const uint8_t down_ev[3] = {FQ_EV_LDOWN, FQ_EV_RDOWN, FQ_EV_MDOWN};
    static const uint8_t up_ev[3] = {FQ_EV_LUP, FQ_EV_RUP, FQ_EV_MUP};
    const uint8_t changed = (uint8_t)(b ^ buttons);
    for (int i = 0; i < 3; i++) {
        if (!(changed & (1u << i))) continue;
        if (b & (1u << i)) {
            buttons |= (uint8_t)(1u << i);
            any_key = true;
            push(down_ev[i], 0, 0);
        } else {
            buttons &= (uint8_t)~(1u << i);
            push(up_ev[i], 0, 0);
        }
    }
}

/* ---- keys from the console: taps are released a few polls later ---- */

volatile bool fq_scripted_keys;

#define MAX_TAPS 8
static struct {
    uint8_t hid;
    uint8_t polls;
} taps[MAX_TAPS];
static uint8_t click_polls, click_buttons;

static void taps_poll(void) {
    for (int i = 0; i < MAX_TAPS; i++)
        if (taps[i].polls && !--taps[i].polls) key(taps[i].hid, false);
    if (click_polls && !--click_polls) set_buttons(0);
}

static void cmd_key(const char *a) {
    unsigned hid, d;
    if (sscanf(a, "%x %u", &hid, &d) == 2) {
        fq_scripted_keys = true;
        key((uint8_t)hid, d != 0);
    } else {
        printf("key HID 0|1 (hex usage)\n");
    }
}

static void cmd_tap(const char *a) {
    unsigned hid, polls = 0;
    if (sscanf(a, "%x %u", &hid, &polls) < 1) {
        printf("tap HID [polls] (hex usage: 28 Enter, 29 Esc, 52 Up, 51 Down, 44 F11, 45 F12)\n");
        return;
    }
    fq_scripted_keys = true;
    for (int i = 0; i < MAX_TAPS; i++)
        if (!taps[i].polls) {
            taps[i].hid = (uint8_t)hid;
            taps[i].polls = (uint8_t)(polls ? polls : 4);
            key((uint8_t)hid, true);
            return;
        }
}

/* "click X Y [r]": the pointer there, a click of the left (or right) button */
static void cmd_click(const char *a) {
    int x, y;
    char r = 0;
    if (sscanf(a, "%d %d %c", &x, &y, &r) < 2) {
        printf("click X Y [r]\n");
        return;
    }
    fq_scripted_keys = true;
    fq_input_warp(x, y);
    push(FQ_EV_MOUSEMOVE, 0, 0);
    set_buttons(r == 'r' ? 2 : 1);
    click_polls = 4;
}

/* "btn 1|0 [r]": the left (or right) button held or let go, where the
 * pointer is (Full Throttle's verb coin: hold, move, let go) */
static void cmd_btn(const char *a) {
    unsigned d = 0;
    char r = 0;
    if (sscanf(a, "%u %c", &d, &r) < 1) {
        printf("btn 1|0 [r]\n");
        return;
    }
    fq_scripted_keys = true;
    const uint8_t bit = r == 'r' ? 2 : 1;
    click_polls = 0;
    set_buttons(d ? (buttons | bit) : (buttons & (uint8_t)~bit));
}

/* "move X Y": the pointer there */
static void cmd_move(const char *a) {
    int x, y;
    if (sscanf(a, "%d %d", &x, &y) == 2) {
        fq_input_warp(x, y);
        push(FQ_EV_MOUSEMOVE, 0, 0);
    }
}

static void cmd_keys(const char *a) {
    (void)a;
    frank_input_report();
    printf("pointer %d,%d in %dx%d, buttons %x\n", ptr_x, ptr_y, bound_w, bound_h, buttons);
}

/* ---- gamepads ---- */

/* every pad there is */
static uint32_t pads(void) {
    uint32_t b = frank_input_pad(0) | frank_input_pad(1) | frank_input_pad_usb();
#ifdef FRANK_HAS_NESPAD
    b |= frank_input_pad_nes(0) | frank_input_pad_nes(1);
#endif
    return b;
}

void fq_input_menu(bool on) {
    menu_on = on;
    buttons = on ? 0 : menu_buttons;   /* one still held from the menu is no click in the game */
    menu_dy = menu_wheel = 0;
    if (on) menu_buttons = 0;
}

bool fq_input_held(uint8_t hid) { return held_keys[hid >> 5] >> (hid & 31) & 1; }

uint32_t fq_input_pads(void) {
    uint32_t p = pads();
    int8_t ax[4];
    frank_input_pad_axes(0, ax);
    if (ax[1] < -64) p |= FRANK_PAD_UP;
    if (ax[1] > 64) p |= FRANK_PAD_DOWN;
    if (ax[0] < -64) p |= FRANK_PAD_LEFT;
    if (ax[0] > 64) p |= FRANK_PAD_RIGHT;
    return p;
}

void fq_input_menu_mouse(int *dy, int *wheel, uint8_t *b) {
    *dy = menu_dy;
    *wheel = menu_wheel;
    *b = menu_buttons;
    menu_dy = menu_wheel = 0;
}

static uint32_t pad_held;
static const struct {
    uint32_t bit;
    uint8_t hid;
} pad_keys[] = {
    {FRANK_PAD_START, 0x29},   /* Escape */
    {FRANK_PAD_SELECT, 0x45},  /* F12: the menu */
    {FRANK_PAD_NORTH, 0x37},   /* '.' */
    {FRANK_PAD_WEST, 0x28},    /* Enter */
    {FRANK_PAD_L1, 0x42},      /* F9 */
    {FRANK_PAD_R1, 0x3E},      /* F5: SCUMM's own menu */
};

static void pad_poll(void) {
    uint32_t b = pads();
    if (menu_on) {   /* what is held when they close does not act in the game */
        pad_held = b;
        return;
    }
    const uint32_t changed = b ^ pad_held;
    for (unsigned i = 0; i < sizeof(pad_keys) / sizeof(pad_keys[0]); i++)
        if (changed & pad_keys[i].bit) key(pad_keys[i].hid, (b & pad_keys[i].bit) != 0);
    if (changed & (FRANK_PAD_SOUTH | FRANK_PAD_EAST)) {
        uint8_t nb = buttons & (uint8_t)~3u;
        if (b & FRANK_PAD_SOUTH) nb |= 1;
        if (b & FRANK_PAD_EAST) nb |= 2;
        set_buttons(nb);
    }
    pad_held = b;
    /* the pointer: the d-pad at a steady speed, the stick proportionally */
    int8_t ax[4];
    frank_input_pad_axes(0, ax);
    const int sp = fq_cfg.pad_speed > 0 ? fq_cfg.pad_speed : 5;
    int dx = 0, dy = 0;
    if (b & FRANK_PAD_LEFT) dx -= 16 * sp / 3;
    if (b & FRANK_PAD_RIGHT) dx += 16 * sp / 3;
    if (b & FRANK_PAD_UP) dy -= 16 * sp / 3;
    if (b & FRANK_PAD_DOWN) dy += 16 * sp / 3;
    if (ax[0] > 16 || ax[0] < -16) dx += ax[0] * sp / 20;
    if (ax[1] > 16 || ax[1] < -16) dy += ax[1] * sp / 20;
    move(dx, dy);
}

void fq_input_tap(const char *hid) { cmd_tap(hid); }

/* ---- the poll ---- */

void fq_input_init(void) {
    frank_input_init();
    frank_console_add("key", cmd_key, "HID 0|1: a key down or up (hex usage)");
    frank_console_add("tap", cmd_tap, "HID [polls]: a key pressed and released (28 Enter, 29 Esc, 44 F11, 45 F12)");
    frank_console_add("click", cmd_click, "X Y [r]: the pointer there and a click (r: the right button)");
    frank_console_add("move", cmd_move, "X Y: the pointer there");
    frank_console_add("btn", cmd_btn, "1|0 [r]: the left (or right) mouse button held or let go");
    frank_console_add("keys", cmd_keys, "the keyboards, mice and pads, the pointer");
}

void fq_input_poll(void) {
    static uint32_t last_us;
    const uint32_t now = time_us_32();
    /* USB's task and PS/2 at most every 1 ms: a tight loop polling keys
     * spent itself in TinyUSB */
    if (now - last_us < 1000) return;
    last_us = now;
    fq_service();
    frank_input_poll();
    taps_poll();
    frank_key_t ev;
    while (frank_input_key(&ev)) key(ev.key, ev.down);
    int dx, dy, wheel;
    uint8_t b;
    if (frank_input_mouse(&dx, &dy, &wheel, &b)) {
        if (menu_on) {
            menu_dy -= dy;   /* frank_input: +y is up (PS/2 and USB alike) */
            menu_wheel += wheel;
            menu_buttons = b & 7;
        } else {
            const int sp = fq_cfg.mouse_speed > 0 ? fq_cfg.mouse_speed : 5;
            move(dx * sp * 16 / 8, -dy * sp * 16 / 8);
            if (!click_polls) set_buttons(b & 7);
            if (wheel > 0) push(FQ_EV_WHEELUP, 0, 0);
            if (wheel < 0) push(FQ_EV_WHEELDOWN, 0, 0);
        }
    }
    pad_poll();
}

bool fq_input_next(fq_event_t *ev) {
    fq_input_poll();
    if (qr == qw) return false;
    *ev = q[qr % QLEN];
    qr++;
    return true;
}

void fq_input_flush(void) {
    fq_input_poll();
    qr = qw;
}

void fq_input_set_bounds(int w, int h) {
    bound_w = w > 0 ? w : 320;
    bound_h = h > 0 ? h : 200;
    clamp_ptr();
}

void fq_input_warp(int x, int y) {
    ptr_x = x;
    ptr_y = y;
    frac_x = frac_y = 0;
    clamp_ptr();
}

/* the pointer in the middle and an event that says so: ScummVM's event manager
 * keeps a position of its own, 0,0 until the first one */
void fq_input_center(void) {
    fq_input_warp(bound_w / 2, bound_h / 2);
    push(FQ_EV_MOUSEMOVE, 0, 0);
}

void fq_input_pointer(int *x, int *y) {
    *x = ptr_x;
    *y = ptr_y;
}

bool fq_input_any_key(void) {
    fq_input_poll();
    const bool k = any_key;
    any_key = false;
    return k;
}
