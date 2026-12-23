/*
 * FRANK Quest — the game list (see browser.h)
 *
 * Every frame the loop reads the buttons, moves the choice, and redraws
 * what changed into ui_back, then copies those rectangles in after the
 * vertical blank. The detail column fades: out as soon as the choice moves,
 * in once it has rested (the picture is read from the card then), its
 * text through text_level_max and its picture and shadow through the
 * palette.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "browser.h"

#include <stdio.h>
#include <string.h>

#include "browser_view.h"
#include "ui_core.h"

#define REST_MS 160          /* the choice still this long: its picture is read */
#define AUTOSTART_MS 3000

static const quest_game_t *games;
static const browser_opts_t *opts;
static int ngames, sel, top;
static const char *note;

static const bv_entry_t *entry_at(int i, void *ctx) {
    (void)ctx;
    static bv_entry_t e;
    e.name = games[i].label;
    e.kind = BV_ROM;
    e.tag = games[i].tag;
    return &e;
}

static void keep_in_view(void) {
    if (sel < top) top = sel;
    if (sel >= top + BV_ROWS) top = sel - BV_ROWS + 1;
    if (top > ngames - BV_ROWS) top = ngames - BV_ROWS;
    if (top < 0) top = 0;
}

/* ---- the chosen entry's picture ---- */

static art_t *art;   /* PSRAM */
static bool have_art;
static int art_for = -1;

static void load_detail(int i) {
    if (i == art_for) return;
    if (!art) art = ui_hal_alloc(sizeof *art);
    have_art = art && opts->picture && opts->picture(i, art);
    if (art && !have_art) quest_pic_blank(art);
    art_for = i;
}

static void detail_palette(void) {
    if (art)
        for (int i = 0; i < art->ncolors; i++) pal_set(ART_BASE + i, art->pal[i]);
}

/* ---- drawing ---- */

static bv_t view(int detail_for) {
    bv_t v = {
        .path = opts->heading,
        .entry = entry_at,
        .count = ngames,
        .sel = sel,
        .top = top,
        .note = note,
        .ok = opts->ok,
        .back = opts->back,
        .no_settings = opts->no_settings,
    };
    if (detail_for >= 0) {
        const quest_game_t *w = &games[detail_for];
        v.art = art_for == detail_for ? art : NULL;
        v.art_note = have_art ? NULL : opts->no_picture;
        v.title = w->label;
        v.year = w->year;
        v.publisher = w->studio;
        v.desc = w->desc;
    }
    return v;
}

static void draw_list(void) {
    ui_back_restore(BV_LIST_RECT);
    bv_t v = view(-1);
    gfx_target(ui_back);
    bv_draw_list(&v);
    gfx_target(NULL);
}

static void draw_footer(void) {
    ui_back_restore(BV_FOOTER_RECT);
    bv_t v = view(-1);
    gfx_target(ui_back);
    bv_draw_footer(&v);
    gfx_target(NULL);
}

/* the detail at level 0..15 (0: nothing), its picture's palette faded with
 * it; show: that palette on the screen now (not while it still has the
 * last screen's picture: the fade-in shows it) */
static void draw_detail(int detail_for, int level, bool show) {
    ui_back_restore(BV_DETAIL_RECT);
    if (level > 0 && detail_for >= 0 && detail_for < ngames) {
        bv_t v = view(detail_for);
        v.sel = detail_for;
        gfx_target(ui_back);
        text_level_max(level);
        bv_draw_detail(&v, 0);
        text_level_max(15);
        gfx_target(NULL);
    }
    if (!show) return;
    pal_begin();
    int k = level * 256 / 15;
    pal_fade(ART_BASE, ART_COLORS, RGB_PAGE, k);
    pal_fade(RAMP_SHADOW, 16, RGB_PAGE, k);
    pal_end();
}

/* ---- the loop ---- */

browser_result_t browser_run(const browser_opts_t *o, const quest_game_t *list, int n, int *chosen) {
    opts = o;
    games = list;
    ngames = n;
    art_for = -1;   /* another list, or the pictures may be new */
    sel = *chosen >= 0 && *chosen < n ? *chosen : 0;
    const char *const notice = o->notice;
    keep_in_view();
    note = notice;

    theme_load_palette();
    gfx_target(ui_bg);
    bv_draw_page(o->board, o->version);
    gfx_target(NULL);
    memcpy(ui_back, ui_bg, GFX_W * GFX_H);
    load_detail(sel);
    detail_palette();
    int detail_for = sel, level = 15, target = 15;
    draw_list();
    draw_footer();
    draw_detail(detail_for, level, false);
    ui_show(0);
    ui_present();
    ui_fade_in(14);
    ui_input_flush();

    uint32_t moved_at = ui_hal_ms(), auto_at = ui_hal_ms();
    int auto_left = o->autostart ? AUTOSTART_MS / 1000 + 1 : 0;
    for (;;) {
        uint32_t held, in = ui_input(&held), now = ui_hal_ms();
        bool list_dirty = false, footer_dirty = ui_hints_stale(), detail_dirty = false;
        int old = sel;

        /* the game set to start at boot: a countdown in the footer, any button stops it */
        if (auto_left) {
            if (in || held) {
                auto_left = 0;
                note = notice;
                footer_dirty = true;
            } else {
                const int left = (int)(AUTOSTART_MS - (now - auto_at) + 999) / 1000;
                if (left <= 0) in = UI_BTN_A;
                else if (left != auto_left || !note || note == notice) {
                    static char line[64];
                    snprintf(line, sizeof line, "Starting %s in %d...", games[sel].label, left);
                    note = line;
                    auto_left = left;
                    footer_dirty = true;
                }
            }
        }

        if (in & UI_BTN_UP) sel--;
        if (in & UI_BTN_DOWN) sel++;
        if (in & (UI_BTN_L | UI_BTN_LEFT)) sel -= BV_ROWS;
        if (in & (UI_BTN_R | UI_BTN_RIGHT)) sel += BV_ROWS;
        if (in & (UI_BTN_UP | UI_BTN_DOWN)) {   /* the ends wrap round */
            if (sel < 0) sel = ngames - 1;
            if (sel >= ngames) sel = 0;
        }
        if (sel < 0) sel = 0;
        if (sel >= ngames) sel = ngames ? ngames - 1 : 0;

        /* typing: the first game whose name starts with the letter */
        int ch = ui_hal_char();
        const int key = ui_hal_key_pressed();
        if (key == 0x4A) sel = 0;                                 /* Home, End */
        if (key == 0x4D) sel = ngames ? ngames - 1 : 0;
        if (ch >= 'A' && ch <= 'Z') ch += 32;
        if (ch)
            for (int k = 1; k <= ngames; k++) {
                const int i = (sel + k) % ngames;
                char f = games[i].label[0];
                if (f >= 'A' && f <= 'Z') f += 32;
                if (f == ch) {
                    sel = i;
                    break;
                }
            }

        if ((in & (UI_BTN_A | UI_BTN_START)) && ngames && (!o->may || o->may(sel))) {
            *chosen = sel;
            ui_fade_out(12);
            return BROWSER_PLAY;
        }
        if ((in & UI_BTN_B) && o->back) {
            ui_fade_out(8);
            return BROWSER_BACK;
        }
        if ((in & UI_BTN_MENU) && !o->no_settings) {
            *chosen = sel;
            ui_fade_out(10);
            return BROWSER_SETTINGS;
        }

        if (sel != old) {
            keep_in_view();
            list_dirty = footer_dirty = true;
            moved_at = now;
            target = 0;   /* the old details out */
        }

        /* the details of a choice that has rested, read once the old ones are out */
        if (detail_for != sel && level == 0 && now - moved_at >= REST_MS && !(held & (UI_BTN_UP | UI_BTN_DOWN))) {
            load_detail(sel);
            detail_palette();
            detail_for = sel;
            target = 15;
        }
        if (detail_for == sel && level == 0 && target == 0) target = 15;   /* moved back to it */
        if (level != target) {
            level = target > level ? (level + 3 > 15 ? 15 : level + 3) : (level > 5 ? level - 5 : 0);
            detail_dirty = true;
        }

        if (list_dirty) draw_list();
        if (footer_dirty) draw_footer();
        if (detail_dirty) draw_detail(detail_for, level, true);
        ui_hal_wait_vblank();
        if (list_dirty) ui_copy_rect(BV_LIST_RECT);
        if (footer_dirty) ui_copy_rect(BV_FOOTER_RECT);
        if (detail_dirty) ui_copy_rect(BV_DETAIL_RECT);
    }
}
