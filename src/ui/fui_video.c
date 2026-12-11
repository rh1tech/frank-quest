/*
 * FRANK Quest - the UI's drawing on fq_video's two frame buffers
 * (frank-idtech1's fui_video.c, frank-amiga's vga_ui_present): draw into the
 * hidden buffer, present it at vblank, then copy what changed back into the
 * new hidden buffer so the next drawing starts from the picture on screen.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <string.h>

#include "fq_platform.h"
#include "fui.h"

#define MAX_DIRTY 64

typedef struct {
    int16_t x0, y0, x1, y1;
} rect_t;
static rect_t dirty[MAX_DIRTY];
static int ndirty;
static bool pal_staged;

uint8_t *fui_back(void) { return fq_video_back(); }

void fui_dirty(int x, int y, int w, int h) {
    int x1 = x + w, y1 = y + h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x1 > FUI_W) x1 = FUI_W;
    if (y1 > FUI_H) y1 = FUI_H;
    if (x >= x1 || y >= y1) return;
    for (int i = 0; i < ndirty; i++) {
        rect_t *r = &dirty[i];
        if (x <= r->x1 && x1 >= r->x0 && y <= r->y1 && y1 >= r->y0) {
            if (x < r->x0) r->x0 = (int16_t)x;
            if (y < r->y0) r->y0 = (int16_t)y;
            if (x1 > r->x1) r->x1 = (int16_t)x1;
            if (y1 > r->y1) r->y1 = (int16_t)y1;
            return;
        }
    }
    if (ndirty == MAX_DIRTY) {
        for (int i = 1; i < ndirty; i++) {
            if (dirty[i].x0 < dirty[0].x0) dirty[0].x0 = dirty[i].x0;
            if (dirty[i].y0 < dirty[0].y0) dirty[0].y0 = dirty[i].y0;
            if (dirty[i].x1 > dirty[0].x1) dirty[0].x1 = dirty[i].x1;
            if (dirty[i].y1 > dirty[0].y1) dirty[0].y1 = dirty[i].y1;
        }
        ndirty = 1;
        fui_dirty(x, y, x1 - x, y1 - y);
        return;
    }
    dirty[ndirty++] = (rect_t){(int16_t)x, (int16_t)y, (int16_t)x1, (int16_t)y1};
}

void fui_dirty_all(void) {
    ndirty = 1;
    dirty[0] = (rect_t){0, 0, FUI_W, FUI_H};
}

void fui_pal(uint8_t i, uint32_t rgb) {
    fq_video_set_entry(i, rgb);
    pal_staged = true;
}

void fui_present(void) {
    if (!ndirty && !pal_staged) {
        fq_video_wait_vsync();   /* one frame per call: the animations' pace */
        return;
    }
    fq_video_flip();
    pal_staged = false;
    uint8_t *dst = fq_video_back();   /* waits for the flip */
    const uint8_t *src = fq_video_front();
    for (int i = 0; i < ndirty; i++) {
        const rect_t *r = &dirty[i];
        const int w = r->x1 - r->x0;
        for (int y = r->y0; y < r->y1; y++)
            memcpy(dst + y * FUI_W + r->x0, src + y * FUI_W + r->x0, (size_t)w);
    }
    ndirty = 0;
}

void fui_sync_back(void) {
    uint8_t *dst = fq_video_back();
    memcpy(dst, fq_video_front(), FUI_W * FUI_H);
    ndirty = 0;
}
