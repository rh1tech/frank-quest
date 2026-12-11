/*
 * FRANK Quest - drawing for the firmware UI (frank-idtech1's fui_gfx.c):
 * rectangles, bevels and the 6x8 font into the hidden frame buffer, marked
 * dirty for fui_present().
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <string.h>

#include "font6x8.h"
#include "fui.h"

void fui_fill(int x, int y, int w, int h, uint8_t c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > FUI_W) w = FUI_W - x;
    if (y + h > FUI_H) h = FUI_H - y;
    if (w <= 0 || h <= 0) return;
    uint8_t *p = fui_back() + y * FUI_W + x;
    for (int r = 0; r < h; r++, p += FUI_W) memset(p, c, (size_t)w);
    fui_dirty(x, y, w, h);
}

void fui_px(int x, int y, uint8_t c) {
    if ((unsigned)x >= FUI_W || (unsigned)y >= FUI_H) return;
    fui_back()[y * FUI_W + x] = c;
    fui_dirty(x, y, 1, 1);
}

static const uint8_t *glyph(char ch) {
    unsigned u = (unsigned char)ch;
    if (u < 32 || u > 126) u = '?';
    return font6x8[u - 32];
}

static int text_n(int x, int y, const char *s, int max_chars, uint8_t c, bool grad) {
    uint8_t *fb = fui_back();
    const int x0 = x;
    for (int n = 0; *s && n < max_chars; s++, n++, x += FUI_FONT_W) {
        const uint8_t *g = glyph(*s);
        for (int r = 0; r < FUI_FONT_H; r++) {
            const int yy = y + r;
            if ((unsigned)yy >= FUI_H || !g[r]) continue;
            const uint8_t cr = grad ? (uint8_t)(c + r) : c;
            for (int k = 0; k < FUI_FONT_W; k++) {
                const int xx = x + k;
                if ((g[r] & (0x80 >> k)) && (unsigned)xx < FUI_W) fb[yy * FUI_W + xx] = cr;
            }
        }
    }
    fui_dirty(x0, y, x - x0, FUI_FONT_H);
    return x;
}

int fui_text_n(int x, int y, const char *s, int max_chars, uint8_t c) { return text_n(x, y, s, max_chars, c, false); }

int fui_text_ramp(int x, int y, const char *s, int max_chars, uint8_t ramp) {
    return text_n(x, y, s, max_chars, ramp, true);
}

int fui_text(int x, int y, const char *s, uint8_t c) { return fui_text_n(x, y, s, 1 << 30, c); }

int fui_text_w(const char *s) { return (int)strlen(s) * FUI_FONT_W; }

void fui_text_center(int x0, int x1, int y, const char *s, uint8_t c) {
    fui_text(x0 + (x1 - x0 - fui_text_w(s)) / 2, y, s, c);
}

void fui_text_right(int x1, int y, const char *s, uint8_t c) { fui_text(x1 - fui_text_w(s), y, s, c); }

void fui_text_outlined(int x, int y, const char *s, uint8_t c, uint8_t outline) {
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (dx || dy) fui_text(x + dx, y + dy, s, outline);
    fui_text(x, y, s, c);
}

void fui_bevel(int x, int y, int w, int h, bool raised, uint8_t lt, uint8_t dk) {
    const uint8_t a = raised ? lt : dk, b = raised ? dk : lt;
    fui_fill(x, y, w, 1, a);
    fui_fill(x, y, 1, h, a);
    fui_fill(x, y + h - 1, w, 1, b);
    fui_fill(x + w - 1, y, 1, h, b);
}

/* 2x, bold (each pixel also one to the right), a colour ramp of 8 steps over
 * the 16 rows (two rows a step), a drop shadow one pixel down and right */
int fui_text_big_w(const char *s) { return (int)strlen(s) * 2 * FUI_FONT_W; }

int fui_text_big(int x, int y, const char *s, uint8_t ramp, uint8_t shadow) {
    uint8_t *fb = fui_back();
    const int x0 = x;
    for (int pass = 0; pass < 2; pass++) {
        x = x0;
        const int ox = pass ? 0 : 2, oy = pass ? 0 : 2;
        for (const char *p = s; *p; p++, x += 2 * FUI_FONT_W) {
            const uint8_t *g = glyph(*p);
            for (int r = 0; r < 16; r++) {
                const uint8_t bits = g[r / 2];
                if (!bits) continue;
                const int yy = y + r + oy;
                if ((unsigned)yy >= FUI_H) continue;
                for (int k = 0; k < 2 * FUI_FONT_W + 1; k++) {
                    const int col = k / 2, colb = (k - 1) / 2;
                    const bool on = (col < 8 && (bits & (0x80 >> col))) || (k > 0 && colb < 8 && (bits & (0x80 >> colb)));
                    const int xx = x + k + ox;
                    if (on && (unsigned)xx < FUI_W) fb[yy * FUI_W + xx] = pass ? (uint8_t)(ramp + r / 2) : shadow;
                }
            }
        }
    }
    fui_dirty(x0, y, x - x0 + 3, 19);
    return x;
}
