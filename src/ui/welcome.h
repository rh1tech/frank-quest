/*
 * FRANK Quest — the welcome screen: QUEST over the sea and an island by night.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

/* Until a button or about eight seconds; faded out */
/* clocks: "504 / 126 / 126 MHz" (CPU, PSRAM, flash) */
void welcome_run(const char *board, const char *version, const char *clocks);
