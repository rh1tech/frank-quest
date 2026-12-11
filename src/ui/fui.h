/*
 * FRANK Quest - the firmware UI (frank-idtech1's fui): the welcome screen,
 * the game launcher (F11) and the F12 settings window, drawn into the hidden
 * frame buffer and shown at vertical blank.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FUI_W 320
#define FUI_H 240

/* ---- fui_video.c: drawing on fq_video's two buffers ---- */

uint8_t *fui_back(void);             /* the hidden buffer */
void fui_dirty(int x, int y, int w, int h);
void fui_dirty_all(void);
void fui_pal(uint8_t i, uint32_t rgb);  /* staged; loaded with the next present */
/* show the back buffer (and the staged palette) at vblank, then bring the
 * new back buffer up to date with what changed */
void fui_present(void);
void fui_sync_back(void);            /* back := front */

/* ---- fui_gfx.c ---- */

#define FUI_FONT_W 6
#define FUI_FONT_H 8

void fui_fill(int x, int y, int w, int h, uint8_t c);
void fui_px(int x, int y, uint8_t c);
int fui_text(int x, int y, const char *s, uint8_t c);           /* returns the end x */
int fui_text_n(int x, int y, const char *s, int max_chars, uint8_t c);
int fui_text_w(const char *s);
void fui_text_center(int x0, int x1, int y, const char *s, uint8_t c);
void fui_text_right(int x1, int y, const char *s, uint8_t c);
/* glyph row r in palette index ramp + r (an 8-step colour ramp) */
int fui_text_ramp(int x, int y, const char *s, int max_chars, uint8_t ramp);
/* text with a 1 px outline all round */
void fui_text_outlined(int x, int y, const char *s, uint8_t c, uint8_t outline);
void fui_bevel(int x, int y, int w, int h, bool raised, uint8_t lt, uint8_t dk);
/* a 2x-scaled bold string (the titles); returns the end x */
int fui_text_big(int x, int y, const char *s, uint8_t ramp, uint8_t shadow);
int fui_text_big_w(const char *s);

/* ---- fui_input.c: keys for the UI ---- */

/* UI keys: HID usages, with these for the navigation */
enum {
    FUI_K_ENTER = 0x28, FUI_K_ESC = 0x29, FUI_K_BACKSPACE = 0x2A, FUI_K_TAB = 0x2B, FUI_K_SPACE = 0x2C,
    FUI_K_F11 = 0x44, FUI_K_F12 = 0x45, FUI_K_HOME = 0x4A, FUI_K_PGUP = 0x4B, FUI_K_DEL = 0x4C,
    FUI_K_END = 0x4D, FUI_K_PGDN = 0x4E, FUI_K_RIGHT = 0x4F, FUI_K_LEFT = 0x50, FUI_K_DOWN = 0x51,
    FUI_K_UP = 0x52, FUI_K_KP_ENTER = 0x58,
};
/* the next key press (HID usage, auto-repeated for the arrows), or -1
 * after timeout_ms (0: do not wait). A click of the left mouse button is
 * Enter, of the right one Escape; the wheel is Up/Down. */
int fui_key(int timeout_ms);
void fui_key_flush(void);

/* ---- fui_shell.c: the welcome screen and the launcher ---- */

typedef struct {
    const char *name;     /* "Monkey Island 2: LeChuck's Revenge" */
    const char *tag;      /* "SCUMM", "SCI"... */
    const char *dir;      /* "mi2" */
} fui_game_t;

/* the welcome screen: the boot log scrolls in its panel */
void fui_welcome(void);
void fui_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void fui_log_hi(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void fui_log_err(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
/* the welcome stays up min_ms at least, or until a key */
void fui_welcome_hold(int min_ms);

/* the launcher; returns the chosen index (the screen stays up, "Loading..."
 * shown). sel: the starting selection. F12 there opens the settings.
 * can_resume (F11 over a running game): Esc or F11 returns -1, the game
 * goes on. */
int fui_launcher(const fui_game_t *games, int n, int sel, bool can_resume);
/* an error screen; returns on a key */
void fui_error(const char *title, const char *line1, const char *line2);
/* a line in the launcher's status area while a game loads */
void fui_loading(const char *name);

/* ---- fui_menu.cpp: the F12 settings window ---- */

/* in_game: over a running game (its picture frozen behind); returns
 * FUI_MENU_* */
enum { FUI_MENU_RESUME = 0, FUI_MENU_LAUNCHER = 1 };
int fui_settings(bool in_game);

#ifdef __cplusplus
}
#endif
