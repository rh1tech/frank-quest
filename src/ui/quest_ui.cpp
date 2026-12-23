/*
 * FRANK Quest — the menus in the firmware's flow (see quest_ui.h), and the
 * settings they show.
 *
 * Over a game the menus' screen is the game's own memory (fq_block: its
 * frame buffers, its screen, its mutexes). It is put aside first, and until
 * it is back nothing of the engine or the mixer may be called: a change that
 * is the engine's (volumes, a save) waits for that.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "quest_ui.h"

#include <stdio.h>
#include <string.h>

#include "common/config-manager.h"
#include "common/error.h"
#include "common/system.h"
#include "engines/engine.h"

extern "C" {
#include "ff.h"
#include "font6x8.h"
#include "fq_platform.h"
#include "frank/audio.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "hardware/clocks.h"
#include "hardware/structs/qmi.h"
#include "browser.h"
#include "browser_view.h"
#include "ingame.h"
#include "settings_ui.h"
#include "ui_core.h"
#include "welcome.h"
void fq_osys_redraw(void);   /* rp2350-system.cpp: the game's frame and palette again */
void fq_fs_lock(void);
void fq_fs_unlock(void);
}

#define BOARD FQ_BOARD_ID
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define SLOTS 9

static bool in_game;        /* the settings over a game, not the list's */
static bool restart_asked;  /* new clocks: from a fresh start */
static const quest_game_t *games;
static int ngames, playing = -1, next_game = -1;

/* ---- the screen: the menus' or the game's ---- */

static bool open_screen(void) {
    fq_sound_hold(true);
    if (in_game && !fq_block_out()) {
        printf("menus: no PSRAM to put the game aside\n");
        fq_sound_hold(false);
        return false;
    }
    fq_input_menu(true);
    if (!fq_video_ui(true)) printf("menus: no 640x480 on this output\n");
    return true;
}

static void close_screen(void) {
    if (in_game) fq_block_in();   /* before the picture is the game's again */
    else memset(fq_block, 0, 2 * FQ_W * FQ_H);
    fq_video_ui(false);
    fq_input_flush();
    fq_input_menu(false);
    fq_sound_hold(false);
}

/* ---- the settings ---- */

static int get_volume(void) { return fq_cfg.volume; }
static void set_volume(int v) {
    fq_cfg.volume = v;
    frank_audio_set_volume(v >= 16 ? 0 : (unsigned)(16 - v) / 2);
}
/* ScummVM's 0..255 shown as 0..16 */
#define LEVEL(name) \
    static int get_##name(void) { return (fq_cfg.name + 8) / 16; } \
    static void set_##name(int v) { fq_cfg.name = v >= 16 ? 255 : v * 16; }
LEVEL(music)
LEVEL(sfx)
LEVEL(speech)
static int get_talk(void) { return fq_cfg.talkspeed / 25; }
static void set_talk(int v) { fq_cfg.talkspeed = v * 25; }
static int get_rate(void) { return fq_cfg.mix_rate == 44100; }
static void set_rate(int v) { fq_cfg.mix_rate = v ? 44100 : 22050; }

static bool audio_ok(int v) {
    static const frank_audio_out_t map[FQ_AUDIO_COUNT] = {FRANK_AUDIO_AUTO, FRANK_AUDIO_HDMI, FRANK_AUDIO_I2S,
        FRANK_AUDIO_PWM, FRANK_AUDIO_SPEAKER, FRANK_AUDIO_HEADPHONES, FRANK_AUDIO_HAT};
    return v == FQ_AUDIO_AUTO || (v > 0 && v < FQ_AUDIO_COUNT && frank_audio_available(map[v]));
}
/* an output this image has not (HDMI on a VGA one, the ini written by the
 * HDMI one) shows as Auto, which is what plays */
static int get_audio(void) { return audio_ok(fq_cfg.audio) ? fq_cfg.audio : FQ_AUDIO_AUTO; }
static void set_audio(int v) { fq_cfg.audio = v; }

static bool crt_offered(void) { return fq_video_crt_available(); }
static bool crt_on(void) { return crt_offered() && fq_cfg.crt; }
static int get_crt(void) { return fq_cfg.crt; }
static void set_crt(int v) { fq_cfg.crt = v; fq_video_apply_cfg(); }
static int get_strength(void) { return fq_cfg.crt_strength; }
static void set_strength(int v) { fq_cfg.crt_strength = v; fq_video_apply_cfg(); }

static const int cpu_mhz[] = {378, 504};
static const int mem_mhz[] = {66, 84, 100, 126, 168};
static int index_of(const int *a, int n, int v) {
    for (int i = 0; i < n; i++)
        if (a[i] >= v) return i;
    return n - 1;
}
static int get_cpu(void) { return index_of(cpu_mhz, 2, fq_cfg.cpu_mhz); }
static void set_cpu(int v) { fq_cfg.cpu_mhz = cpu_mhz[v]; }
static bool cpu_changeable(void) { return fq_cfg_fit_cpu(378) == 378; }
/* a board's own top may lie between two of the steps: the step above stands for it */
static bool mem_ok(int v, int top) { return v == 0 || mem_mhz[v - 1] < top; }
static int get_psram(void) { return index_of(mem_mhz, 5, fq_cfg.psram_mhz); }
static void set_psram(int v) { fq_cfg.psram_mhz = mem_mhz[v] > FRANK_PSRAM_MHZ ? FRANK_PSRAM_MHZ : mem_mhz[v]; }
static bool psram_ok(int v) { return mem_ok(v, FRANK_PSRAM_MHZ); }
static int get_flash(void) { return index_of(mem_mhz, 5, fq_cfg.flash_mhz); }
static void set_flash(int v) { fq_cfg.flash_mhz = mem_mhz[v] > FRANK_FLASH_MHZ ? FRANK_FLASH_MHZ : mem_mhz[v]; }
static bool flash_ok(int v) { return mem_ok(v, FRANK_FLASH_MHZ); }

static int get_welcome(void) { return !fq_cfg.skip_welcome; }
static void set_welcome(int v) { fq_cfg.skip_welcome = !v; }

/* start at boot: over a game, this one or not; in the list, any found */
static const char *boot_names[66];
static bool g_game(void) { return in_game; }
static bool g_list(void) { return !in_game; }
static int get_autostart(void) {
    if (in_game) return !strcmp(fq_cfg.autostart, games[playing].id);
    for (int i = 0; i < ngames; i++)
        if (!strcmp(fq_cfg.autostart, games[i].id)) return i + 1;
    return 0;
}
static void set_autostart(int v) {
    snprintf(fq_cfg.autostart, sizeof fq_cfg.autostart, "%s", !v ? "" : in_game ? games[playing].id : games[v - 1].id);
}

static const char *version_text(void) { return "v" FQ_VERSION "  \xC2\xB7  " BOARD; }
static const char *clocks_text(void) {
    static char buf[48];
    const unsigned sys = (unsigned)(clock_get_hz(clk_sys) / 1000000);
    const unsigned m1 = (qmi_hw->m[1].timing & QMI_M1_TIMING_CLKDIV_BITS) >> QMI_M1_TIMING_CLKDIV_LSB;
    const unsigned m0 = (qmi_hw->m[0].timing & QMI_M0_TIMING_CLKDIV_BITS) >> QMI_M0_TIMING_CLKDIV_LSB;
    snprintf(buf, sizeof buf, "%u / %u / %u MHz", sys, m1 ? sys / m1 : 0, m0 ? sys / m0 : 0);
    return buf;
}
static const char *memory_text(void) {
    static char buf[24];
    snprintf(buf, sizeof buf, "%u KB free", (unsigned)(fq_heap_game_free() / 1024));
    return buf;
}
static void restart_board(void) {
    fq_cfg_save();
    frank_reboot_clean(false);
}

static const char *const audio_opts[] = {"Auto", "HDMI", "I2S DAC", "PWM", "Speaker", "Headphones", "HAT"};
static const char *const rate_opts[] = {"22 kHz", "44 kHz"};
static const char *const cpu_opts[] = {"378 MHz", "504 MHz"};
static const char *const mem_opts[] = {"66 MHz", "84 MHz", "100 MHz", "126 MHz", "168 MHz"};
static const char *const crt_opts[] = {"Off", "Scanlines", "Aperture grille"};

#define CLOCK_HELP " Leaving the menu restarts the board; if it hangs, the defaults come back."

/* label, kind, lo, hi, opts, visible, opt_ok, var, get, set, run, text, help */
#define INT_(l, lo, hi, vis, g, s, h) {l, SI_INT, lo, hi, nullptr, vis, nullptr, nullptr, g, s, nullptr, nullptr, h}
#define INTV(l, lo, hi, v, h) {l, SI_INT, lo, hi, nullptr, nullptr, nullptr, v, nullptr, nullptr, nullptr, nullptr, h}
#define BOOLV(l, v, h) {l, SI_BOOL, 0, 1, nullptr, nullptr, nullptr, v, nullptr, nullptr, nullptr, nullptr, h}
#define BOOL_(l, vis, g, s, h) {l, SI_BOOL, 0, 1, nullptr, vis, nullptr, nullptr, g, s, nullptr, nullptr, h}
#define RADIO(l, hi, o, vis, ok, g, s, h) {l, SI_RADIO, 0, hi, o, vis, ok, nullptr, g, s, nullptr, nullptr, h}
#define ACTION(l, r, h) {l, SI_ACTION, 0, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, r, nullptr, h}
#define INFO(l, t, h) {l, SI_INFO, 0, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, t, h}

static const si_item_t picture[] = {
    RADIO("CRT effect", 2, crt_opts, crt_offered, nullptr, get_crt, set_crt,
          "A tube monitor's look on the game: dark lines, and with the grille its red, green and blue stripes."),
    INT_("Scanlines", 0, 10, crt_on, get_strength, set_strength, "How dark the lines between the picture's lines are."),
    BOOLV("Full height", &fq_cfg.full_height,
          "The game's 200 lines over the whole screen, as a VGA monitor showed them. Off: 1:1, black above and below."),
    BOOLV("FPS counter", &fq_cfg.show_fps, "Pictures a second, core 0's idle time and the sound's share of core 1, top right."),
};
static const si_item_t sound[] = {
    RADIO("Output", FQ_AUDIO_COUNT - 1, audio_opts, nullptr, audio_ok, get_audio, set_audio,
          "Auto: HDMI with an HDMI picture, else the board's DAC. From leaving the menu. DEL held at power-on: the board's."),
    INT_("Volume", 0, 16, nullptr, get_volume, set_volume, "Everything the board plays."),
    INT_("Music", 0, 16, nullptr, get_music, set_music, "The games' music: AdLib, iMUSE, MIDI."),
    INT_("Effects", 0, 16, nullptr, get_sfx, set_sfx, "Sound effects."),
    INT_("Speech", 0, 16, nullptr, get_speech, set_speech, "The voices of the CD releases."),
    RADIO("Mixer", 1, rate_opts, nullptr, nullptr, get_rate, set_rate,
          "The rate the sound is mixed at. 22 kHz takes half the time. From the next start."),
};
static const si_item_t game[] = {
    BOOLV("Subtitles", &fq_cfg.subtitles, "Text with the speech."),
    INT_("Text speed", 0, 10, nullptr, get_talk, set_talk, "How soon a line leaves the screen, where the game asks for it."),
};
static const si_item_t controls[] = {
    INTV("Mouse speed", 1, 10, &fq_cfg.mouse_speed, "The pointer's speed with a mouse."),
    INTV("Gamepad speed", 1, 10, &fq_cfg.pad_speed,
         "The pointer's, with the stick or the D-pad. A: left click, B: right click, X: Enter, Y: skip a line, Start: Esc."),
};
static si_item_t system_items[] = {
    RADIO("CPU clock", 1, cpu_opts, cpu_changeable, nullptr, get_cpu, set_cpu, "The processor's speed (504 by default)." CLOCK_HELP),
    RADIO("PSRAM clock", 4, mem_opts, nullptr, psram_ok, get_psram, set_psram, "At most: the game's memory." CLOCK_HELP),
    RADIO("Flash clock", 4, mem_opts, nullptr, flash_ok, get_flash, set_flash, "At most: the firmware's memory." CLOCK_HELP),
    ACTION("Default clocks", fq_cfg_default_clocks, "504 MHz and the memories' own, from the next start."),
    BOOL_("Welcome screen", nullptr, get_welcome, set_welcome, "The island by night when the board starts."),
    BOOL_("Start at boot", g_game, get_autostart, set_autostart,
          "This game starts by itself at boot; a button in the first 3 seconds shows the list."),
    RADIO("Start at boot", 0, boot_names, g_list, nullptr, get_autostart, set_autostart,
          "What starts by itself at boot; a button in the first 3 seconds shows the list."),
    ACTION("Restart the board", restart_board, "At once: a running game is not saved."),
    INFO("Clocks now", clocks_text, "CPU, PSRAM and flash, as they run."),
    INFO("Game memory", memory_text, "The PSRAM a game has left."),
    INFO("Version", version_text, "FRANK Quest: ScummVM's adventure games for the FRANK boards. rh1.tech"),
};
static const si_cat_t cats[] = {
    {"Picture", picture, COUNT(picture), nullptr},
    {"Sound", sound, COUNT(sound), nullptr},
    {"Game", game, COUNT(game), nullptr},
    {"Controls", controls, COUNT(controls), nullptr},
    {"System", system_items, COUNT(system_items), nullptr},
};

static void run_settings(void) {
    const fq_cfg_t was = fq_cfg;
    boot_names[0] = "Off";
    for (int i = 0; i < ngames && i < COUNT(boot_names) - 1; i++) boot_names[i + 1] = games[i].label;
    for (int i = 0; i < COUNT(system_items); i++)
        if (system_items[i].opts == boot_names) system_items[i].hi = ngames;
    static const settings_ui_ctx_t ctx = {BOARD, FQ_VERSION, cats, COUNT(cats), nullptr, nullptr, nullptr};
    settings_ui_run(&ctx);
    fq_cfg_save();
    if (fq_cfg.audio != was.audio) fq_sound_switch(fq_cfg.audio);
    fq_video_apply_cfg();
    if (fq_cfg.cpu_mhz != was.cpu_mhz || fq_cfg.psram_mhz != was.psram_mhz || fq_cfg.flash_mhz != was.flash_mhz)
        restart_asked = true;
    if (restart_asked && !in_game) {
        printf("settings: new clocks, restarting\n");
        frank_reboot_clean(false);
    }
}

/* the settings that are the engine's, into the running game */
static void sync_engine(void) {
    ConfMan.setInt("music_volume", fq_cfg.music);
    ConfMan.setInt("sfx_volume", fq_cfg.sfx);
    ConfMan.setInt("speech_volume", fq_cfg.speech);
    ConfMan.setBool("subtitles", fq_cfg.subtitles != 0);
    ConfMan.setInt("talkspeed", fq_cfg.talkspeed);
    g_engine->syncSoundSettings();
}

/* ---- the list ---- */

static bool game_picture(int i, art_t *art) { return quest_pic_load(games[i].id, 0, art, ART_COLORS); }

static browser_result_t run_list(int *sel, bool autostart) {
    static const char *const none = "Its last scene is shown here once it has been played";
    for (;;) {
        const browser_opts_t o = {BOARD, FQ_VERSION, "Games on the card", "Play", nullptr, autostart, in_game, false,
                                  nullptr, game_picture, none};
        const browser_result_t r = browser_run(&o, games, ngames, sel);
        if (r != BROWSER_SETTINGS) return r;
        autostart = false;
        run_settings();
    }
}

static void cmd_play(const char *a);

void quest_ui_init(void) {
    frank_console_add("play", cmd_play, "FOLDER: that game of the list"); ui_init(); }

void quest_ui_welcome(void) {
    in_game = false;
    if (open_screen()) welcome_run(BOARD, FQ_VERSION, clocks_text());
}

/* a line in the middle of the game's picture while the game loads */
static void note(const char *what, const char *name) {
    char s[53];
    snprintf(s, sizeof s, "%s %.40s...", what, name);
    uint8_t *fb = fq_video_back();
    memset(fb, 0, FQ_W * FQ_H);
    int x = (FQ_W - 6 * (int)strlen(s)) / 2;
    for (const char *c = s; *c; c++, x += 6) {
        const uint8_t *g = font6x8[(*c >= 32 && *c < 127 ? *c : '?') - 32];
        for (int r = 0; r < 8; r++)
            for (int k = 0; k < 6; k++)
                if (g[r] & (0x80 >> k)) fb[(116 + r) * FQ_W + x + k] = 1;
    }
    static uint8_t rgb[768];
    rgb[3] = 0xC8, rgb[4] = 0x78, rgb[5] = 0xE8;
    fq_video_set_palette(rgb);
    fq_video_flip();
}

/* "play FOLDER": that game, from the list or over another one (tests) */
static char play_dir[48];

bool quest_ui_play_asked(void) { return play_dir[0] != 0; }

static void cmd_play(const char *a) {
    snprintf(play_dir, sizeof play_dir, "%s", a ? a : "");
    if (play_dir[0] && playing < 0) fq_input_tap("28");   /* the list's Enter */
}

static void play_choice(int *sel) {
    if (!play_dir[0]) return;
    int i = 0;
    while (i < ngames && strcmp(games[i].id, play_dir)) i++;
    if (i < ngames) *sel = i;
    else printf("play: no %s\n", play_dir);
    play_dir[0] = 0;
}

int quest_ui_list(const quest_game_t *list, int n, int sel) {
    static bool started;
    in_game = false;
    /* straight to a game: the welcome or "looking" page is still up */
    if ((next_game >= 0 || play_dir[0]) && fq_video_ui_on()) close_screen();
    playing = -1;
    games = list;
    ngames = n;
    if (next_game >= 0 && next_game < n) {   /* chosen over the last game */
        sel = next_game;
    } else if (play_dir[0]) {
        play_choice(&sel);
    } else {
        open_screen();
        const int a = started ? 0 : get_autostart();
        if (a) sel = a - 1;
        frank_boot_ok();   /* the menus are up: this boot counts as good */
        run_list(&sel, a != 0);
        play_choice(&sel);
        close_screen();
    }
    started = true;
    next_game = -1;
    note("Loading", games[sel].label);
    return sel;
}

/* ---- messages ---- */

/* New folders on the card are looked at: a page of the menus, up to the list */
void quest_ui_looking(const char *name) {
    static bool shown;
    const bool first = !shown || !fq_video_ui_on();
    shown = true;
    if (!fq_video_ui_on()) {
        in_game = false;
        open_screen();
    }
    theme_load_palette();
    gfx_target(ui_back);
    bv_draw_page(BOARD, FQ_VERSION);
    text_draw_center(&font_title, GFX_W / 2, 190, "Looking for new games", RAMP_ACCENT);
    text_draw_center(&font_body, GFX_W / 2, 236, name, RAMP_TEXT);
    text_draw_center(&font_small, GFX_W / 2, UI_FOOTER_Y + 30, "Only once for each new folder", RAMP_CHROME);
    gfx_target(nullptr);
    if (first) ui_show(0);
    ui_present();
    ui_show(256);
    ui_hal_wait_vblank();
    ui_hal_wait_vblank();   /* the colours take effect with the next one */
}

static void message(const char *title, const char *line1, const char *line2, const char *hint, bool (*ready)(void)) {
    printf("%s: %s %s\n", title, line1, line2 ? line2 : "");
    theme_load_palette();
    gfx_target(ui_back);
    bv_draw_page(BOARD, FQ_VERSION);
    text_draw_center(&font_title, GFX_W / 2, 190, title, RAMP_ACCENT);
    text_draw_center(&font_body, GFX_W / 2, 236, line1, RAMP_TEXT);
    if (line2) text_draw_center(&font_body, GFX_W / 2, 260, line2, RAMP_TEXT);
    if (hint) text_draw_center(&font_small, GFX_W / 2, UI_FOOTER_Y + 30, hint, RAMP_CHROME);
    gfx_target(nullptr);
    ui_show(0);
    ui_present();
    ui_fade_in(12);
    ui_input_flush();
    for (int f = 1;; f++) {
        const uint32_t in = ui_input(nullptr);
        if (ready ? f % 30 == 0 && ready() : in & (UI_BTN_A | UI_BTN_B | UI_BTN_START | UI_BTN_MENU)) break;
        ui_hal_wait_vblank();
    }
    ui_fade_out(8);
}

/* An engine's error(): what it says, then a clean start. Nothing of the game
 * is needed any more, so its memory is not put aside. */
extern "C" void fq_game_error(const char *text) {
    static bool again;
    if (again || playing < 0) frank_reboot_clean(false);
    again = true;
    char a[72], b[72] = "";
    while (*text == '\n' || *text == ' ') text++;
    int n = (int)strcspn(text, "\n"), cut = n;
    if (n > 68) {
        for (cut = 68; cut > 30 && text[cut] != ' ';) cut--;
        snprintf(b, sizeof b, "%.*s", n - cut > 68 ? 68 : n - cut, text + cut);
    }
    snprintf(a, sizeof a, "%.*s", cut, text);
    in_game = false;
    fq_input_flush();
    if (open_screen()) message("The game stopped", a, b[0] ? b : nullptr, "Any key: back to the list", nullptr);
    frank_reboot_clean(false);
}

void quest_ui_wait(const char *title, const char *line1, const char *line2, const char *hint, bool (*ready)(void)) {
    in_game = false;
    open_screen();
    frank_boot_ok();
    message(title, line1, line2, hint, ready);
}

/* ---- the game's picture ---- */

/* its 200 lines of the 240 on screen, copied while they are there */
static uint8_t *shot;   /* PSRAM, kept */
static uint8_t shot_rgb[256][3];

static bool take_shot(void) {
    if (!shot) shot = (uint8_t *)fq_persist_malloc(SHOT_W * SHOT_H);
    if (!shot) return false;
    fq_video_wait_flip();
    if (fq_video_is_big()) {   /* one pixel of each 2x2.4 */
        for (int y = 0; y < SHOT_H; y++) {
            const uint8_t *s = fq_video_front() + y * FQ_UI_H / SHOT_H * FQ_UI_W;
            for (int x = 0; x < SHOT_W; x++) shot[y * SHOT_W + x] = s[x * 2];
        }
    } else {
        memcpy(shot, fq_video_front() + (FQ_H - SHOT_H) / 2 * FQ_W, SHOT_W * SHOT_H);
    }
    memcpy(shot_rgb, fq_video_palette(), sizeof shot_rgb);
    return true;
}

void quest_ui_keep_picture(void) {
    if (playing >= 0 && take_shot()) quest_pic_save(games[playing].id, 0, shot, &shot_rgb[0][0]);
}

/* ---- the save slots ---- */

static quest_game_t slots[SLOTS];
static bool slot_used[SLOTS];
static char slot_name[SLOTS][12];

/* the engines' own names: quest-FOLDER.s01 (SCUMM), quest-FOLDER.001 */
static bool save_exists(const char *id, int slot) {
    char p[96];
    FILINFO fi;
    bool ok = false;
    for (int k = 0; k < 2 && !ok; k++) {
        snprintf(p, sizeof p, k ? "/quest/saves/quest-%s.%03d" : "/quest/saves/quest-%s.s%02d", id, slot);
        fq_fs_lock();
        ok = f_stat(p, &fi) == FR_OK && fi.fsize > 0;
        fq_fs_unlock();
    }
    return ok;
}

static bool slot_picture(int i, art_t *art) {
    return slot_used[i] && quest_pic_load(games[playing].id, i + 1, art, ART_COLORS);
}
static bool slot_may_load(int i) { return slot_used[i]; }

/* 1..SLOTS, 0: left */
static int choose_slot(bool save) {
    static int sel;
    for (int i = 0; i < SLOTS; i++) {
        slot_used[i] = save_exists(games[playing].id, i + 1);
        snprintf(slot_name[i], sizeof slot_name[i], "Slot %d", i + 1);
        slots[i] = games[playing];
        slots[i].label = slot_name[i];
        slots[i].tag = slot_used[i] ? "saved" : "empty";
        slots[i].year = games[playing].label;
        slots[i].studio = nullptr;
        slots[i].desc = save && slot_used[i] ? "Saving here takes the place of what is in it." : nullptr;
    }
    const browser_opts_t o = {BOARD, FQ_VERSION, save ? "Save the game in" : "Load the game from", save ? "Save" : "Load",
                              nullptr, false, true, true, save ? nullptr : slot_may_load, slot_picture,
                              save ? "What is on the screen now goes here" : "Nothing saved here, or an older save"};
    return browser_run(&o, slots, SLOTS, &sel) == BROWSER_PLAY ? sel + 1 : 0;
}

/* ---- over a game ---- */

void quest_ui_playing(const quest_game_t *list, int n, int sel) {
    games = list;
    ngames = n;
    playing = sel;
}

int quest_ui_next(void) { return next_game; }

static void tell(const char *title, const char *line1, const char *line2) {
    if (!open_screen()) return;
    message(title, line1, line2, "Any key", nullptr);
    close_screen();
}

bool quest_ui_over_game(bool to_list) {
    if (playing < 0 || !g_engine) return false;
    in_game = true;
    next_game = -1;
    g_engine->pauseEngine(true);
    const bool can_save = g_engine->canSaveGameStateCurrently(), can_load = g_engine->canLoadGameStateCurrently();
    if (!take_shot() || !open_screen()) {
        g_engine->pauseEngine(false);
        in_game = false;
        return false;
    }
    quest_pic_save(games[playing].id, 0, shot, &shot_rgb[0][0]);
    bool leave = false;
    int save = 0, load = 0;
    for (;;) {
        ig_result_t r = IG_QUIT;
        if (!to_list) {
            const ingame_ctx_t ic = {shot, shot_rgb, games[playing].label,
                                     (can_save ? 1u << IG_SAVE : 0) | (can_load ? 1u << IG_LOAD : 0)};
            r = ingame_menu(&ic);
        }
        if (r == IG_RESUME) break;
        if (r == IG_SETTINGS) {
            run_settings();
        } else if (r == IG_SAVE) {
            if ((save = choose_slot(true))) break;
        } else if (r == IG_LOAD) {
            if ((load = choose_slot(false))) break;
        } else {
            int sel = playing;
            if (run_list(&sel, false) == BROWSER_PLAY) {
                leave = sel != playing;
                if (leave) next_game = sel;
                break;
            }
            if (to_list) break;
        }
    }
    close_screen();
    if (restart_asked) {
        printf("settings: new clocks, restarting\n");
        frank_reboot_clean(false);
    }
    if (!leave) {
        sync_engine();
        if (save) {
            char desc[24];
            snprintf(desc, sizeof desc, "FRANK slot %d", save);
            const Common::Error e = g_engine->saveGameState(save, desc);   /* SCUMM: on its next pass */
            if (e.getCode() == Common::kNoError) quest_pic_save(games[playing].id, save, shot, &shot_rgb[0][0]);
            else tell("Not saved", "The game could not save.", e.getDesc().c_str());
        } else if (load) {
            const Common::Error e = g_engine->loadGameState(load);
            if (e.getCode() != Common::kNoError) tell("Not loaded", "The game could not load that slot.", e.getDesc().c_str());
        }
    }
    g_engine->pauseEngine(false);
    fq_input_flush();
    fq_osys_redraw();
    in_game = false;
    return leave;
}
