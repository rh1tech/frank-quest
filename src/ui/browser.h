/*
 * FRANK Quest — the lists with a picture beside them: the games on the card
 * (the chosen one's last screen and facts), and a game's save slots.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdbool.h>

#include "quest_games.h"

typedef enum { BROWSER_PLAY, BROWSER_SETTINGS, BROWSER_BACK } browser_result_t;

typedef struct {
    const char *board, *version;
    const char *heading;          /* over the list */
    const char *ok;               /* what A does */
    const char *notice;           /* in the footer; NULL: the position */
    bool autostart;               /* the chosen one starts by itself after a
                                   * countdown unless a button is pressed */
    bool back;                    /* B and F11 leave: BROWSER_BACK */
    bool no_settings;
    bool (*may)(int i);           /* NULL: any can be chosen */
    /* the picture of entry i, in at most ART_COLORS; false: the night sky
     * (what, a line over it) */
    bool (*picture)(int i, art_t *art);
    const char *no_picture;
} browser_opts_t;

/* Shows the list (faded in) with *sel chosen, until one is taken
 * (BROWSER_PLAY, its index in *sel), the settings are asked for or it is
 * left; faded out either way. */
browser_result_t browser_run(const browser_opts_t *o, const quest_game_t *list, int n, int *sel);
