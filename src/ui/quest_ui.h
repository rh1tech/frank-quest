/*
 * FRANK Quest — the menus in the firmware's flow: the welcome screen, the
 * game list, the menu over a paused game, its save slots, the settings.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdbool.h>

#include "quest_games.h"

#ifdef __cplusplus
extern "C" {
#endif

void quest_ui_init(void);
void quest_ui_welcome(void);
/* The list, no game running: the one chosen. The first time the game set to
 * start by itself does after a countdown. The screen is the game's after it. */
int quest_ui_list(const quest_game_t *games, int n, int sel);
/* A message, no game running: shown until ready() (looked at twice a second)
 * is true; NULL: until a key */
void quest_ui_wait(const char *title, const char *line1, const char *line2, const char *hint, bool (*ready)(void));

/* Over the running game (its engine paused here): its menu, or straight to
 * the list. True: leave the game (for quest_ui_next()). */
bool quest_ui_over_game(bool to_list);
/* the game chosen from the list over another; -1: none, the list itself */
int quest_ui_next(void);
/* "play FOLDER" on the console: the running game is to end for it */
bool quest_ui_play_asked(void);
/* the running game, for the above */
void quest_ui_playing(const quest_game_t *games, int n, int sel);
/* the running game ends: its last scene for the list */
void quest_ui_keep_picture(void);
/* the page while a new folder is looked at; the list follows */
void quest_ui_looking(const char *name);

#ifdef __cplusplus
}
#endif
