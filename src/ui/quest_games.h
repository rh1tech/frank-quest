/*
 * FRANK Quest — a game of the list as the menus show it: its facts
 * (quest_info.c) and its picture, the screen it was last left at.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "art.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *label;             /* its title */
    const char *tag;               /* its engine: "SCUMM", "SCI" ... */
    const char *id;                /* its folder's name: the pictures' too */
    const char *year, *studio, *desc;   /* NULL: not known */
} quest_game_t;

/* the facts of a game by the detector's name for it; false: none */
bool quest_info(const char *key, const char **year, const char **studio, const char **desc);

/* The pictures: 320x200 and 256 colours, /quest/saves/ID.pic, a save slot's
 * ID.N.pic (slot 0: the game's own). Black screens are not kept. */
bool quest_pic_save(const char *id, int slot, const uint8_t *px, const uint8_t *rgb);
/* in at most maxc colours; false: none */
bool quest_pic_load(const char *id, int slot, art_t *art, int maxc);
bool quest_pic_exists(const char *id, int slot);
/* a night sky with the title over it, for a game without one */
void quest_pic_blank(art_t *art);

/* A picture of 256-colour indices to at most maxc colours (median cut over
 * the colours used, weighted by how much): map[i] is index i's new one,
 * out[0..*n-1] the new colours (0xRRGGBB) */
void quest_reduce(const uint8_t *px, int npx, const uint8_t (*pal)[3], int maxc, uint8_t map[256],
                  uint32_t *out, int *n);

#ifdef __cplusplus
}
#endif
