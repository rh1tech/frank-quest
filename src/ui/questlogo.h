/*
 * FRANK Quest — the logo, FRANK in silver and QUEST in gold, in letters
 * after the adventures' own titles: masks of tools/mklogo.py, coloured and
 * bevelled here.
 *
 * Its colours are the palette's last LOGO_COLORS entries (theme.h's
 * LOGO_BASE): questlogo_palette() sets them in pal_master.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

typedef enum { LOGO_QUEST_BIG, LOGO_FRANK_BIG, LOGO_QUEST_SMALL, LOGO_FRANK_SMALL } questlogo_t;

void questlogo_palette(void);
int questlogo_width(questlogo_t which);
/* with its top left at x, y, into the current target (gfx.h) */
void questlogo_draw(int x, int y, questlogo_t which);
