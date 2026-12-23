/*
 * FRANK Quest — the games' pictures (see quest_games.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stdio.h>
#include <string.h>

#include "ff.h"
#include "quest_games.h"
#include "scene.h"
#include "ui_hal.h"

#define PIC_W 320
#define PIC_H 200
#define PIC_BYTES (PIC_W * PIC_H)

/* FatFs is used by both cores (frank_quest_fs.c) */
extern void fq_fs_lock(void);
extern void fq_fs_unlock(void);

void quest_reduce(const uint8_t *px, int npx, const uint8_t (*pal)[3], int maxc, uint8_t map[256],
                uint32_t *out, int *n) {
    static uint32_t count[256] UI_PSRAM_BSS;
    static uint8_t idx[256] UI_PSRAM_BSS;
    memset(count, 0, sizeof count);
    for (int i = 0; i < npx; i++) count[px[i]]++;
    int used = 0;
    for (int i = 0; i < 256; i++)
        if (count[i]) idx[used++] = (uint8_t)i;
    /* boxes are runs of idx[]: split the one with the widest channel at its
     * weighted median until there are maxc */
    typedef struct { int start, end; } box_t;
    static box_t box[256] UI_PSRAM_BSS;
    int nb = used ? 1 : 0;
    box[0] = (box_t){0, used};
    while (nb < maxc) {
        int best = -1, best_range = 0, best_ch = 0;
        for (int b = 0; b < nb; b++) {
            if (box[b].end - box[b].start < 2) continue;
            for (int ch = 0; ch < 3; ch++) {
                int lo = 255, hi = 0;
                for (int k = box[b].start; k < box[b].end; k++) {
                    const int v = pal[idx[k]][ch];
                    if (v < lo) lo = v;
                    if (v > hi) hi = v;
                }
                const int r = (hi - lo) * (ch == 1 ? 3 : 2);   /* green counts most to the eye */
                if (r > best_range) best_range = r, best = b, best_ch = ch;
            }
        }
        if (best < 0) break;
        box_t *bx = &box[best];
        /* by the channel (insertion sort: a box has at most 256 entries) */
        for (int k = bx->start + 1; k < bx->end; k++) {
            const uint8_t e = idx[k];
            int j = k - 1;
            while (j >= bx->start && pal[idx[j]][best_ch] > pal[e][best_ch]) idx[j + 1] = idx[j], j--;
            idx[j + 1] = e;
        }
        uint64_t total = 0, acc = 0;
        for (int k = bx->start; k < bx->end; k++) total += count[idx[k]];
        int cut = bx->start + 1;
        for (int k = bx->start; k < bx->end - 1; k++) {
            acc += count[idx[k]];
            cut = k + 1;
            if (acc * 2 >= total) break;
        }
        box[nb++] = (box_t){cut, bx->end};
        bx->end = cut;
    }
    memset(map, 0, 256);
    for (int b = 0; b < nb; b++) {
        uint64_t s[3] = {0, 0, 0}, w = 0;
        for (int k = box[b].start; k < box[b].end; k++) {
            const uint32_t c = count[idx[k]];
            for (int ch = 0; ch < 3; ch++) s[ch] += (uint64_t)pal[idx[k]][ch] * c;
            w += c;
            map[idx[k]] = (uint8_t)b;
        }
        if (!w) w = 1;
        out[b] = (uint32_t)(s[0] / w) << 16 | (uint32_t)(s[1] / w) << 8 | (uint32_t)(s[2] / w);
    }
    *n = nb;
}

/* ---- the files: "FQP1", 256 RGB, the pixels ---- */

static void path_of(char *p, size_t n, const char *id, int slot) {
    if (slot) snprintf(p, n, "/quest/saves/%s.%d.pic", id, slot);
    else snprintf(p, n, "/quest/saves/%s.pic", id);
}

bool quest_pic_save(const char *id, int slot, const uint8_t *px, const uint8_t *rgb) {
    /* mostly one colour (a black screen between two rooms): no picture */
    static uint32_t count[256] UI_PSRAM_BSS;
    memset(count, 0, sizeof count);
    for (int i = 0; i < PIC_BYTES; i++) count[px[i]]++;
    if (!slot)
        for (int i = 0; i < 256; i++)
            if (count[i] > PIC_BYTES * 97u / 100) return false;
    char p[96];
    path_of(p, sizeof p, id, slot);
    FIL f;
    UINT a = 0, b = 0, c = 0;
    fq_fs_lock();
    bool ok = f_open(&f, p, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK;
    if (ok) {
        ok = f_write(&f, "FQP1", 4, &a) == FR_OK && f_write(&f, rgb, 768, &b) == FR_OK &&
             f_write(&f, px, PIC_BYTES, &c) == FR_OK && c == PIC_BYTES;
        ok = f_close(&f) == FR_OK && ok;
        if (!ok) f_unlink(p);
    }
    fq_fs_unlock();
    return ok;
}

bool quest_pic_exists(const char *id, int slot) {
    char p[96];
    path_of(p, sizeof p, id, slot);
    FILINFO fi;
    fq_fs_lock();
    const bool ok = f_stat(p, &fi) == FR_OK && fi.fsize == 4 + 768 + PIC_BYTES;
    fq_fs_unlock();
    return ok;
}

bool quest_pic_load(const char *id, int slot, art_t *art, int maxc) {
    static uint8_t rgb[256][3] UI_PSRAM_BSS;
    char p[96], magic[4];
    path_of(p, sizeof p, id, slot);
    FIL f;
    UINT a = 0, b = 0, c = 0;
    fq_fs_lock();
    bool ok = f_open(&f, p, FA_READ) == FR_OK;
    if (ok) {
        ok = f_read(&f, magic, 4, &a) == FR_OK && a == 4 && !memcmp(magic, "FQP1", 4) &&
             f_read(&f, rgb, 768, &b) == FR_OK && b == 768 && f_read(&f, art->px, PIC_BYTES, &c) == FR_OK && c == PIC_BYTES;
        f_close(&f);
    }
    fq_fs_unlock();
    if (!ok) return false;
    uint8_t map[256];
    quest_reduce(art->px, PIC_BYTES, (const uint8_t (*)[3])rgb, maxc, map, art->pal, &art->ncolors);
    for (int i = 0; i < PIC_BYTES; i++) art->px[i] = map[art->px[i]];
    art->w = PIC_W;
    art->h = PIC_H;
    return true;
}

void quest_pic_blank(art_t *art) {
    art->w = PIC_W;
    art->h = PIC_H;
    art->ncolors = SCENE_COLORS;
    scene_colors(art->pal, 40);
    scene_draw(art->px, PIC_W, PIC_H, 18, 2, 0);
}
