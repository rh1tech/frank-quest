/*
 * FRANK Quest — the menu screens rendered on the desktop, through the same
 * drawing code as the firmware, to PPM files (tools/host_render.sh makes
 * PNGs of them). The games' pictures come from $SD (a copy of the card's root).
 *
 *   SD=/path/to/card host_render OUT_DIR
 *
 * FN_PIO=1 shows the colours of the PIO output (the DC-balanced levels).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dirent.h>

#include "ff.h"
#include "ui/quest_games.h"
#include "ui/browser.h"
#include "ui/ingame.h"
#include "ui/settings_ui.h"
#include "ui/ui_core.h"
#include "ui/welcome.h"

/* ---- FatFs on stdio ---- */

static void sd_path(char *out, size_t n, const char *p) {
    const char *root = getenv("SD") ? getenv("SD") : ".";
    snprintf(out, n, "%s/%s", root, p);
}
FRESULT f_open(FIL *f, const char *path, int mode) {
    char p[512];
    sd_path(p, sizeof p, path);
    f->fp = fopen(p, mode & FA_WRITE ? "wb" : "rb");
    return f->fp ? FR_OK : FR_NO_FILE;
}
FRESULT f_read(FIL *f, void *buf, UINT n, UINT *got) {
    *got = (UINT)fread(buf, 1, n, f->fp);
    return FR_OK;
}
FRESULT f_write(FIL *f, const void *buf, UINT n, UINT *put) {
    *put = (UINT)fwrite(buf, 1, n, f->fp);
    return FR_OK;
}
FRESULT f_unlink(const char *path) { return (void)path, FR_OK; }
void fq_fs_lock(void) {}
void fq_fs_unlock(void) {}
FRESULT f_lseek(FIL *f, FSIZE_t pos) { return fseek(f->fp, (long)pos, SEEK_SET) ? FR_NO_FILE : FR_OK; }
FRESULT f_close(FIL *f) {
    fclose(f->fp);
    return FR_OK;
}
FRESULT f_opendir(FFDIR *d, const char *path) {
    char p[512];
    sd_path(p, sizeof p, path);
    return (d->d = opendir(p)) ? FR_OK : FR_NO_FILE;
}
FRESULT f_readdir(FFDIR *d, FILINFO *fi) {
    struct dirent *e;
    do e = readdir(d->d);
    while (e && e->d_name[0] == '.');
    memset(fi, 0, sizeof *fi);
    if (!e) return FR_OK;
    snprintf(fi->fname, sizeof fi->fname, "%s", e->d_name);
    fi->fattrib = e->d_type == DT_DIR ? AM_DIR : 0;
    return FR_OK;
}
FRESULT f_closedir(FFDIR *d) { return closedir(d->d), FR_OK; }
FRESULT f_stat(const char *path, FILINFO *fi) {
    FIL f;
    if (f_open(&f, path, FA_READ) != FR_OK) return FR_NO_FILE;
    fseek(f.fp, 0, SEEK_END);
    fi->fsize = (FSIZE_t)ftell(f.fp);
    f_close(&f);
    return FR_OK;
}

/* ---- ui_hal on the desktop ---- */

static uint8_t fb[UI_SCREEN_W * UI_SCREEN_H];
static uint32_t pal_shown[256];
static uint32_t ms;
static int pio;
static const char *out_dir;

/* a scripted run: buttons held over frames, the screen saved at others */
typedef struct {
    int frame;
    uint32_t buttons;   /* held from this frame on */
    const char *dump;   /* or the screen saved as this */
} step_t;
static const step_t *script;
static int frame;
static uint32_t held_now;

static void write_ppm(const char *name) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s%s.ppm", out_dir, name, pio ? "_pio" : "");
    FILE *f = fopen(p, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", UI_SCREEN_W, UI_SCREEN_H);
    for (int i = 0; i < UI_SCREEN_W * UI_SCREEN_H; i++) {
        const uint32_t c = ui_hal_quantize(pal_shown[fb[i]]);
        fputc((int)(c >> 16 & 255), f), fputc((int)(c >> 8 & 255), f), fputc((int)(c & 255), f);
    }
    fclose(f);
    printf("%s\n", p);
}

uint8_t *ui_hal_fb(void) { return fb; }
void ui_hal_wait_vblank(void) {
    ms += 16;
    frame++;
    for (const step_t *st = script; st && st->frame >= 0; st++) {
        if (st->frame != frame) continue;
        if (st->dump) write_ppm(st->dump);
        else held_now = st->buttons;
    }
}
void ui_hal_palette(const uint32_t *rgb) { memcpy(pal_shown, rgb, sizeof pal_shown); }
void *ui_hal_alloc(size_t n) { return calloc(1, n); }
uint32_t ui_hal_ms(void) { return ms; }
uint32_t ui_hal_buttons(void) { return held_now; }
bool ui_hal_kbd_hints(void) { return getenv("KBD") != NULL; }
bool ui_hal_text_crisp(void) { return getenv("CVBS") != NULL; }
bool ui_hal_shadow(void) { return !ui_hal_text_crisp(); }
void ui_hal_audio(const int16_t *s, int n) { (void)s, (void)n; }
int ui_hal_char(void) { return 0; }
int ui_hal_key_pressed(void) { return 0; }
bool ui_hal_key_held(uint8_t k) { (void)k; return false; }
uint32_t ui_hal_pad_raw(int d, int p) { (void)d, (void)p; return 0; }
uint32_t ui_hal_quantize(uint32_t c) {
    uint32_t out = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
        int v = (c >> sh) & 255;
        v = pio ? ui_balanced_level(v) : (v >> 3) * 255 / 31;
        out |= (uint32_t)v << sh;
    }
    return out;
}

static void run(const step_t *s) {
    script = s;
    frame = 0;
    held_now = 0;
}

/* ---- a settings page to look at (the firmware's are src/quest_ui.cpp's) ---- */

static int v_crt = 1, v_str = 5, v_full, v_fps = 1;
static const char *const crt_opts[] = {"Off", "Scanlines", "Aperture grille"};
static const si_item_t picture[] = {
    {"CRT effect", SI_RADIO, 0, 2, crt_opts, .var = &v_crt,
     .help = "A tube monitor's look on the game: dark lines between the picture's lines, and with the grille its red, "
             "green and blue stripes. HDMI on the HSTX boards."},
    {"Scanlines", SI_INT, 0, 10, .var = &v_str, .help = "How dark the lines between the picture's lines are."},
    {"Full height", SI_BOOL, .var = &v_full, .help = "The game's 200 lines over the whole screen."},
    {"FPS counter", SI_BOOL, .var = &v_fps, .help = "Frames a second, top right."},
};
static const si_cat_t cats[] = {
    {"Picture", picture, 4, NULL}, {"Sound", picture, 2, NULL}, {"Game", picture, 2, NULL},
    {"Controls", picture, 2, NULL}, {"System", picture, 1, NULL},
};

static quest_game_t games[32];
static bool game_picture(int i, art_t *art) { return quest_pic_load(games[i].id, 0, art, ART_COLORS); }
static quest_game_t slots[9];
static bool slot_picture(int i, art_t *art) { return !strcmp(slots[i].tag, "empty") ? false : quest_pic_load("mi1", 0, art, ART_COLORS); }

int main(int argc, char **argv) {
    out_dir = argc > 1 ? argv[1] : ".";
    pio = getenv("FN_PIO") != NULL;
    ui_init();

    static const step_t s_welcome[] = {{70, 0, "welcome"}, {265, UI_BTN_A, NULL}, {-1, 0, NULL}};
    run(s_welcome);
    welcome_run("M2", "3.00", "504 / 168 / 126 MHz");

    static const char *const list[][3] = {
        {"dott", "Day of the Tentacle", "SCUMM"}, {"ft", "Full Throttle", "SCUMM"}, {"gob1", "Gobliiins", "GOB"},
        {"gob2", "Gobliins 2", "GOB"}, {"gob3", "Goblins 3", "GOB"},
        {"indy4", "Indiana Jones and the Fate of Atlantis", "SCUMM"}, {"kq5", "King's Quest V", "SCI"},
        {"kyra1", "The Legend of Kyrandia", "KYRA"}, {"kyra2", "The Hand of Fate", "KYRA"},
        {"lsl1", "Leisure Suit Larry 1", "SCI"}, {"mi1", "The Secret of Monkey Island", "SCUMM"},
        {"qfg1vga", "Quest for Glory I", "SCI"}, {"samnmax", "Sam & Max Hit the Road", "SCUMM"}, {"sq1", "Space Quest I", "SCI"}};
    const int n = (int)(sizeof list / sizeof list[0]);
    for (int i = 0; i < n; i++) {
        games[i].id = list[i][0];
        games[i].label = list[i][1];
        games[i].tag = list[i][2];
        quest_info(list[i][0], &games[i].year, &games[i].studio, &games[i].desc);
    }
    static const step_t s_browser[] = {
        {40, 0, "browser"}, {42, UI_BTN_DOWN, NULL}, {44, 0, NULL}, {100, 0, "browser_none"},
        {102, UI_BTN_A, NULL}, {-1, 0, NULL}};
    run(s_browser);
    int sel = 10;
    const browser_opts_t bo = {.board = "M2", .version = "3.00", .heading = "Games on the card", .ok = "Play",
                               .picture = game_picture, .no_picture = "Its last scene is shown here once it has been played"};
    browser_run(&bo, games, n, &sel);

    for (int i = 0; i < 9; i++) {
        static char names[9][16];
        snprintf(names[i], sizeof names[i], "Slot %d", i + 1);
        slots[i] = (quest_game_t){.label = names[i], .tag = i < 3 ? "saved" : "empty", .id = "mi1"};
    }
    static const step_t s_slots[] = {{40, 0, "slots"}, {42, UI_BTN_B, NULL}, {-1, 0, NULL}};
    run(s_slots);
    sel = 1;
    const browser_opts_t so = {.board = "M2", .version = "3.00", .heading = "Save the game in", .ok = "Save", .back = true,
                               .no_settings = true, .picture = slot_picture, .no_picture = "Nothing saved here"};
    browser_run(&so, slots, 9, &sel);

    static const step_t s_settings[] = {
        {30, UI_BTN_A, NULL}, {32, 0, NULL}, {60, 0, "settings"},
        {62, UI_BTN_B, NULL}, {64, 0, NULL}, {66, UI_BTN_B, NULL}, {68, 0, NULL}, {-1, 0, NULL}};
    run(s_settings);
    static const settings_ui_ctx_t ctx = {.board = "M2", .version = "3.00", .cats = cats, .ncats = 5};
    settings_ui_run(&ctx);

    static art_t art;
    static uint8_t rgb[256][3];
    if (!quest_pic_load("mi1", 0, &art, ART_COLORS)) quest_pic_blank(&art);
    for (int i = 0; i < art.ncolors; i++)
        rgb[i][0] = (uint8_t)(art.pal[i] >> 16), rgb[i][1] = (uint8_t)(art.pal[i] >> 8), rgb[i][2] = (uint8_t)art.pal[i];
    static const step_t s_ingame[] = {{30, 0, "ingame"}, {32, UI_BTN_B, NULL}, {-1, 0, NULL}};
    run(s_ingame);
    const ingame_ctx_t ic = {.shot = art.px, .rgb = (const uint8_t (*)[3])rgb, .title = "The Secret of Monkey Island", .offer = ~0u};
    ingame_menu(&ic);
    return 0;
}
