/*
 * FRANK Quest — the welcome screen (see welcome.h): QUEST in bevelled letters
 * over the night scene (scene.h), which moves by palette cycling alone.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "welcome.h"

#include <stdio.h>
#include <string.h>

#include "questlogo.h"
#include "scene.h"
#include "ui_core.h"

#define LOGO_Y 74
#define SUB_Y 226
#define FOOT1_Y 440
#define FOOT2_Y 460
#define FRAMES 480

static void outlined_center(const font_t *f, int y, const char *s, uint8_t r) {
    const int w = text_width(f, s, -1), x = GFX_W / 2 - w / 2;
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++)
            if (dx * dx + dy * dy <= 5 && (dx || dy)) text_draw(f, x + dx, y + dy, s, RAMP_SHADOW);
    text_draw(f, x, y, s, r);
}

static void colours(unsigned frame) {
    uint32_t rgb[SCENE_COLORS];
    scene_colors(rgb, frame);
    for (int i = 0; i < SCENE_COLORS; i++) pal_set(ART_BASE + i, rgb[i]);
}

void welcome_run(const char *board, const char *version, const char *clocks) {
    theme_load_palette();
    colours(0);
    scene_draw(ui_back, GFX_W, GFX_H, 0, 1, ART_BASE);
    gfx_target(ui_back);
    questlogo_draw(GFX_W / 2 - questlogo_width(LOGO_FRANK_BIG) / 2, 22, LOGO_FRANK_BIG);
    questlogo_draw(GFX_W / 2 - questlogo_width(LOGO_QUEST_BIG) / 2, LOGO_Y, LOGO_QUEST_BIG);
    outlined_center(&font_bold, SUB_Y, "CLASSIC ADVENTURE GAMES", RAMP_TEXT);
    /* the version, the board and its clocks, and the author, at the foot */
    char foot[96];
    snprintf(foot, sizeof foot, "v%s  \xC2\xB7  %s  \xC2\xB7  %s", version, board, clocks);
    outlined_center(&font_small, FOOT1_Y, foot, RAMP_TEXT);
    outlined_center(&font_small, FOOT2_Y, "\xC2\xA9 2026 Mikhail Matveev, https://rh1.tech", RAMP_TEXT);
    gfx_target(NULL);
    ui_show(0);
    ui_present();
    ui_input_flush();
    for (unsigned f = 0; f < FRAMES && !ui_input(NULL); f++) {
        colours(f);
        ui_show(f < 16 ? ui_ease_io((int)f + 1, 16) : 256);
        ui_hal_wait_vblank();
    }
    ui_fade_out(16);
}
