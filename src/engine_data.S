/*
 * ScummVM's own tables for its engines (dists/engine-data, GPL-2.0-or-later
 * as ScummVM), in flash: no file of theirs has to be on the card.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifdef FQ_FREEWARE   /* boards with 8 MB of flash and more */
.macro table sym, file
    .section .rodata.\sym, "a"
    .balign 4
    .global \sym, \sym\()_end
\sym:
    .incbin "\file"
\sym\()_end:
.endm

    table fq_kyra_dat, "dists/engine-data/KYRA.DAT"
    table fq_queen_tbl, "dists/engine-data/queen.tbl"
    table fq_lure_dat, "dists/engine-data/lure.dat"
    table fq_drascula_dat, "dists/engine-data/drascula.dat"
#endif
