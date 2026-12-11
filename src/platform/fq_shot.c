/*
 * FRANK Quest - "~C shot~": the screen as shown (the 8-bit frame and its
 * palette) over the console, for tools/fq.py to save as a PNG.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Format: "SHOT 320 240", a line of 768 palette bytes in hex, 240 lines of
 * 320 pixels in hex, "SHOT END".
 */

#include <stdio.h>

#include "fq_platform.h"
#include "frank/platform.h"

static void hex_line(const uint8_t *p, int n) {
    static const char hx[] = "0123456789abcdef";
    char buf[2 * 320 + 2];
    int k = 0;
    for (int i = 0; i < n; i++) {
        buf[k++] = hx[p[i] >> 4];
        buf[k++] = hx[p[i] & 15];
        if (k >= (int)sizeof(buf) - 2) {
            buf[k] = 0;
            fputs(buf, stdout);
            k = 0;
        }
    }
    buf[k++] = '\n';
    buf[k] = 0;
    fputs(buf, stdout);
}

static void cmd_shot(const char *a) {
    (void)a;
    const uint8_t *f = fq_video_front();
    const uint8_t *pal = fq_video_palette();
    printf("SHOT %d %d\n", FQ_W, FQ_H);
    hex_line(pal, 768);
    for (int y = 0; y < FQ_H; y++) {
        hex_line(f + y * FQ_W, FQ_W);
        frank_watchdog_feed();
    }
    printf("SHOT END\n");
    fflush(stdout);
}

void fq_shot_init(void) {
    frank_console_add("shot", cmd_shot, "the screen: 320x240 pixels and the palette in hex (tools/fq.py shot)");
}
