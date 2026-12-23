/*
 * FRANK Quest — the night the welcome screen shows: a headland and
 * an island over the sea under the moon. Drawn
 * once; the stars, the sea and the lights move by palette cycling, as in the
 * games themselves.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdint.h>

#define SCENE_COLORS 64

/* the scene at 1/div size (1: 640x480), its rows from y0 on, w x h pixels:
 * colours 0..SCENE_COLORS-1, plus base */
void scene_draw(uint8_t *dst, int w, int h, int y0, int div, uint8_t base);
/* its colours at a frame of the animation, into rgb[SCENE_COLORS] */
void scene_colors(uint32_t *rgb, unsigned frame);
