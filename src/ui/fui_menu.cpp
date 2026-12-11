/*
 * FRANK Quest - the F12 settings window: frank-idtech1's (frank-amiga's prefs
 * editor: a list of the settings on the left, the selected one's gadget in a
 * group frame on the right, a status line, confirmations), in the colours of
 * the launcher: a night-blue body, ScummVM's orange title bar, gold. It opens
 * over the frozen game (or over the launcher), the game paused, its sound too.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The window uses palette entries 240..255 only. The game picture around it
 * keeps the game's palette: its pixels in that range are moved to the
 * nearest colour below 240 while the window is open.
 */

#include <stdio.h>
#include <string.h>

#include "fq_platform.h"
#include "frank/audio.h"
#include "frank/platform.h"
#include "fui.h"
#include "hardware/clocks.h"

#include "common/config-manager.h"
#include "common/error.h"
#include "common/system.h"
#include "engines/engine.h"

extern "C" void fq_osys_redraw(void);       /* rp2350-system.cpp: the game's frame and palette again */
extern "C" int fq_sound_switch(int out);     /* fq_sound.c */
extern "C" const char *fq_game_title(void);  /* frank_quest_main.cpp: the game running, or NULL */

/* ---- palette (240..255) ---- */

enum {
    U_BODY = 240, U_WELL, U_LT, U_DK, U_TEXT, U_DIM, U_WHITE, U_SEL, U_SEL_UNF, U_AMBER,
    U_TB1, U_TB2, U_TB3, U_KNOB, U_SEL_LT, U_SHADOW,
};

static const uint32_t ui_rgb[16] = {
    0x1A1838, /* body: night blue */
    0x0A0920, /* recessed wells */
    0x8C88B8, /* bevel light */
    0x04040C, /* bevel dark */
    0xE8DCC0, /* text: parchment */
    0x8880A0, /* dim text */
    0xFFFFFF,
    0xD07010, /* selection: ScummVM orange */
    0x5A3410, /* selection, unfocused */
    0xFFD860, /* gold */
    0xFFB040, 0xE07818, 0x8C3C08, /* title bar, top to bottom */
    0x6A6890, /* slider knob */
    0xFFB050, /* selection bevel light */
    0x000000,
};

/* ---- layout ---- */

#define WX0 8
#define WY0 12
#define WX1 312
#define WY1 228
#define TB_H 11
#define CRUMB_Y (WY0 + TB_H + 5)
#define LX0 14
#define LX1 150
#define LY0 40
#define LY1 202
#define RX0 156
#define RX1 306
#define ROW_H 11
#define SY0 207
#define SY1 223

/* ---- the settings model ---- */

enum { K_SUB, K_INT, K_BOOL, K_RADIO, K_ACTION };

struct node_t {
    const char *label;
    uint8_t kind;
    const node_t *kids;
    int nkids;
    int lo, hi, step;
    const char *const *opts;
    bool (*opt_ok)(int v);
    int (*get)(void);
    void (*set)(int v);
    void (*run)(void);
    bool (*visible)(void);
    const char *help;
};

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

static bool in_game;
static char status_msg[40];
static int result;
static bool close_now;

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static int node_get(const node_t *n) {
    const int v = n->get();
    return n->kind == K_BOOL ? v != 0 : clampi(v, n->lo, n->hi);
}

static bool g_game(void) { return in_game && g_engine != nullptr; }

/* ScummVM's sound settings, into the running game */
static void sync_sound(void) {
    if (!g_game()) return;
    ConfMan.setInt("music_volume", fq_cfg.music);
    ConfMan.setInt("sfx_volume", fq_cfg.sfx);
    ConfMan.setInt("speech_volume", fq_cfg.speech);
    ConfMan.setBool("subtitles", fq_cfg.subtitles != 0);
    ConfMan.setInt("talkspeed", fq_cfg.talkspeed);
    g_engine->syncSoundSettings();
}

static int get_volume(void) { return fq_cfg.volume; }
static void set_volume(int v) {
    fq_cfg.volume = v;
    frank_audio_set_volume(v >= 16 ? 0 : (unsigned)(16 - v) / 2);
}
/* ScummVM's 0..255 shown as 0..16 */
static int to16(int v) { return (v + 8) / 16; }
static int from16(int v) { return v >= 16 ? 255 : v * 16; }
static int get_music(void) { return to16(fq_cfg.music); }
static void set_music(int v) { fq_cfg.music = from16(v); sync_sound(); }
static int get_sfx(void) { return to16(fq_cfg.sfx); }
static void set_sfx(int v) { fq_cfg.sfx = from16(v); sync_sound(); }
static int get_speech(void) { return to16(fq_cfg.speech); }
static void set_speech(int v) { fq_cfg.speech = from16(v); sync_sound(); }
static int get_audio(void) { return fq_cfg.audio; }
static bool audio_ok(int v) {
    static const frank_audio_out_t map[FQ_AUDIO_COUNT] = {FRANK_AUDIO_AUTO, FRANK_AUDIO_HDMI, FRANK_AUDIO_I2S,
        FRANK_AUDIO_PWM, FRANK_AUDIO_SPEAKER, FRANK_AUDIO_HEADPHONES, FRANK_AUDIO_HAT};
    return v >= 0 && v < FQ_AUDIO_COUNT && frank_audio_available(map[v]);
}
static void set_audio(int v) {
    fq_cfg.audio = v;
    fq_sound_switch(v);
    snprintf(status_msg, sizeof(status_msg), "Sound: %s", fq_sound_output());
}
static int get_rate(void) { return fq_cfg.mix_rate == 44100; }
static void set_rate(int v) { fq_cfg.mix_rate = v ? 44100 : 22050; }

static int get_subs(void) { return fq_cfg.subtitles; }
static void set_subs(int v) { fq_cfg.subtitles = v; sync_sound(); }
static int get_talk(void) { return fq_cfg.talkspeed; }
static void set_talk(int v) { fq_cfg.talkspeed = v; sync_sound(); }

static int save_slot = 1;
static int get_slot(void) { return save_slot; }
static void set_slot(int v) { save_slot = v; }

static void notice(const char *title, const char *line1, const char *line2);
static bool confirm(const char *title, const char *text);

static void do_save_game(void) {
    if (!g_engine->canSaveGameStateCurrently()) {
        notice("Save", "The game cannot save right now.", "Try again where it can.");
        return;
    }
    char desc[24];
    snprintf(desc, sizeof(desc), "FRANK slot %d", save_slot);
    Common::Error e = g_engine->saveGameState(save_slot, desc);
    /* SCUMM writes it on its next pass: once the window is closed */
    if (e.getCode() == Common::kNoError) snprintf(status_msg, sizeof(status_msg), "Saving to slot %d", save_slot);
    else notice("Save", "The game was not saved.", e.getDesc().c_str());
}

static void do_load_game(void) {
    if (!g_engine->canLoadGameStateCurrently()) {
        notice("Load", "The game cannot load right now.", nullptr);
        return;
    }
    Common::Error e = g_engine->loadGameState(save_slot);
    if (e.getCode() == Common::kNoError) {
        close_now = true;   /* back into the loaded game */
    } else {
        notice("Load", "Nothing loaded from that slot.", e.getDesc().c_str());
    }
}

static void do_launcher(void) {
    if (confirm("Game list", "Leave the game for the list?")) {
        result = FUI_MENU_LAUNCHER;
        close_now = true;
    }
}

static int get_mouse(void) { return fq_cfg.mouse_speed; }
static void set_mouse(int v) { fq_cfg.mouse_speed = v; }
static int get_pad(void) { return fq_cfg.pad_speed; }
static void set_pad(int v) { fq_cfg.pad_speed = v; }
static int get_fps(void) { return fq_cfg.show_fps; }
static void set_fps(int v) { fq_cfg.show_fps = v; }
static int get_skipw(void) { return fq_cfg.skip_welcome; }
static void set_skipw(int v) { fq_cfg.skip_welcome = v; }

static const int cpu_mhz[] = {0, 252, 378, 504};
static int get_cpu(void) {
    for (int i = 0; i < 4; i++)
        if (cpu_mhz[i] == fq_cfg.cpu_mhz) return i;
    return 0;
}
static void set_cpu(int v) { fq_cfg.cpu_mhz = cpu_mhz[v]; }

static void do_save(void) {
    if (fq_cfg_save()) snprintf(status_msg, sizeof(status_msg), "Saved to frank-quest.ini");
    else notice("Save settings", "Could not write", "/quest/frank-quest.ini");
}

static void do_about(void) {
    char l1[48], l2[48];
    snprintf(l1, sizeof(l1), "%s  CPU %u MHz  sound %s", FQ_BOARD_ID,
             (unsigned)(clock_get_hz(clk_sys) / 1000000), fq_sound_output());
    snprintf(l2, sizeof(l2), "free: game heap %u KB, SRAM %u KB", (unsigned)(fq_heap_game_free() / 1024),
             (unsigned)(frank_sram_free() / 1024));
    notice("frank-quest " FQ_VERSION, l1, l2);
}

static void do_restart(void) {
    if (confirm("Restart", "Restart the board?")) frank_reboot_clean(false);
}

static void do_close(void) { close_now = true; }

static const char *const audio_opts[] = {"Auto", "HDMI", "I2S DAC", "PWM", "Speaker", "Headphones", "DAC HAT"};
static const char *const rate_opts[] = {"22050 Hz", "44100 Hz"};
static const char *const cpu_opts[] = {"Build", "252 MHz", "378 MHz", "504 MHz"};

#define INT_(l, lo_, hi_, st, g, s, h) {l, K_INT, nullptr, 0, lo_, hi_, st, nullptr, nullptr, g, s, nullptr, nullptr, h}
#define BOOL_(l, g, s, vis, h) {l, K_BOOL, nullptr, 0, 0, 1, 1, nullptr, nullptr, g, s, nullptr, vis, h}
#define RADIO_(l, o, ok, g, s, h) {l, K_RADIO, nullptr, 0, 0, COUNT(o) - 1, 1, o, ok, g, s, nullptr, nullptr, h}
#define ACT_(l, r, vis, h) {l, K_ACTION, nullptr, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr, r, vis, h}
#define SUB_(l, k, vis, h) {l, K_SUB, k, COUNT(k), 0, 0, 0, nullptr, nullptr, nullptr, nullptr, nullptr, vis, h}

static const node_t sound_kids[] = {
    INT_("Master volume", 0, 16, 1, get_volume, set_volume, "Everything the board\nplays."),
    INT_("Music", 0, 16, 1, get_music, set_music, "The games' music:\nAdLib, iMUSE, MIDI."),
    INT_("Effects", 0, 16, 1, get_sfx, set_sfx, "Sound effects."),
    INT_("Speech", 0, 16, 1, get_speech, set_speech, "Voices of the CD\ntalkie releases."),
    RADIO_("Output", audio_opts, audio_ok, get_audio, set_audio,
           "Auto: HDMI with an\nHDMI picture, else\nthe board's DAC.\nSwitched at once."),
    RADIO_("Mixer rate", rate_opts, nullptr, get_rate, set_rate,
           "22050 Hz costs half\nthe time; from the\nnext game."),
};

static const node_t game_kids[] = {
    BOOL_("Subtitles", get_subs, set_subs, nullptr, "Text with speech."),
    INT_("Text speed", 0, 250, 10, get_talk, set_talk, "How long lines stay\non screen."),
    INT_("Slot", 1, 9, 1, get_slot, set_slot, "The save slot used\nbelow."),
    ACT_("Save game", do_save_game, nullptr, "Saves to the slot\nabove (/quest/saves)."),
    ACT_("Load game", do_load_game, nullptr, "Loads the slot\nabove."),
    ACT_("Game list", do_launcher, nullptr, "Back to the list of\ngames (also F11)."),
};

static const node_t controls_kids[] = {
    INT_("Mouse speed", 1, 10, 1, get_mouse, set_mouse, "The pointer's speed\nwith a mouse."),
    INT_("Pad speed", 1, 10, 1, get_pad, set_pad,
         "The pointer's speed\nwith a gamepad.\nA: left click\nB: right click\nStart: Esc"),
};

static const node_t display_kids[] = {
    BOOL_("Show FPS", get_fps, set_fps, nullptr, "Frames a second and\nthe sound's load,\ntop right."),
    BOOL_("Skip welcome", get_skipw, set_skipw, nullptr, "Straight to the list\nat power-on."),
};

static const node_t system_kids[] = {
    RADIO_("CPU clock", cpu_opts, nullptr, get_cpu, set_cpu,
           "From the next start\n(save the settings).\nA clock that fails\ngoes back by itself."),
    ACT_("About", do_about, nullptr, "The board, the clock,\nthe free memory."),
    ACT_("Restart board", do_restart, nullptr, "A clean restart."),
};

static const node_t root_kids[] = {
    SUB_("Sound", sound_kids, nullptr, "The output, the\nvolumes."),
    SUB_("Game", game_kids, g_game, "Subtitles, saving\nand loading."),
    SUB_("Controls", controls_kids, nullptr, "Mouse and gamepad."),
    SUB_("Display", display_kids, nullptr, "Frame counter,\nwelcome screen."),
    SUB_("System", system_kids, nullptr, "Clock, board, restart."),
    ACT_("Save settings", do_save, nullptr, "Keeps these settings\nin frank-quest.ini."),
    ACT_("Game list", do_launcher, g_game, "Back to the list of\ngames (also F11)."),
    ACT_("Close", do_close, nullptr, "Back (also F12, Esc)."),
};

static const node_t root = {"Settings", K_SUB, root_kids, COUNT(root_kids), 0, 0, 0, nullptr, nullptr,
                            nullptr, nullptr, nullptr, nullptr, nullptr};

#define MAX_ROWS 24

static int rows_of(const node_t *n, const node_t **out) {
    int c = 0;
    for (int i = 0; i < n->nkids && c < MAX_ROWS; i++)
        if (!n->kids[i].visible || n->kids[i].visible()) out[c++] = &n->kids[i];
    return c;
}

static void value_text(const node_t *n, char *buf, size_t len) {
    buf[0] = 0;
    switch (n->kind) {
    case K_INT: snprintf(buf, len, "%d", node_get(n)); break;
    case K_BOOL: snprintf(buf, len, "%s", node_get(n) ? "On" : "Off"); break;
    case K_RADIO: snprintf(buf, len, "%s", n->opts[node_get(n) - n->lo]); break;
    case K_SUB: snprintf(buf, len, ">"); break;
    default: break;
    }
}

/* ---- navigation ---- */

#define MAX_DEPTH 3
#define LIST_ROWS ((LY1 - LY0 - 4) / ROW_H)
static const node_t *stack[MAX_DEPTH];
static int sel_stack[MAX_DEPTH], top_stack[MAX_DEPTH];
static int depth;

/* ---- drawing ---- */

static void title_bar(int x0, int y0, int x1, const char *title, const char *right) {
    for (int r = 0; r < TB_H; r++) fui_fill(x0, y0 + r, x1 - x0, 1, r < 4 ? U_TB1 : r < 8 ? U_TB2 : U_TB3);
    fui_bevel(x0 + 2, y0 + 1, 11, TB_H - 2, true, U_SEL_LT, U_TB3);
    fui_fill(x0 + 6, y0 + 4, 3, 3, U_DK);
    fui_text(x0 + 18, y0 + 2, title, U_DK);
    if (right) fui_text_right(x1 - 5, y0 + 2, right, U_DK);
}

static void stud(int x, int y) {
    fui_fill(x, y, 2, 2, U_DK);
    fui_px(x, y, U_AMBER);
}

static void window(int x0, int y0, int x1, int y1, const char *title, const char *right) {
    fui_fill(x0 + 3, y0 + 3, x1 - x0, y1 - y0, U_SHADOW);
    fui_fill(x0, y0, x1 - x0, y1 - y0, U_BODY);
    fui_bevel(x0, y0, x1 - x0, y1 - y0, true, U_LT, U_DK);
    title_bar(x0 + 1, y0 + 1, x1 - 1, title, right);
    stud(x0 + 3, y1 - 4);
    stud(x1 - 5, y1 - 4);
}

static void well(int x0, int y0, int x1, int y1, uint8_t fill) {
    fui_bevel(x0, y0, x1 - x0, y1 - y0, false, U_LT, U_DK);
    fui_fill(x0 + 1, y0 + 1, x1 - x0 - 2, y1 - y0 - 2, fill);
}

static void ridge(int x0, int y0, int x1, int y1, const char *title) {
    fui_bevel(x0, y0, x1 - x0, y1 - y0, false, U_LT, U_DK);
    fui_bevel(x0 + 1, y0 + 1, x1 - x0 - 2, y1 - y0 - 2, true, U_LT, U_DK);
    if (title) {
        const int w = fui_text_w(title);
        fui_fill(x0 + 7, y0 - 4, w + 4, FUI_FONT_H, U_BODY);
        fui_text(x0 + 9, y0 - 4, title, U_AMBER);
    }
}

static void knob(int x, int y, bool on) {
    fui_bevel(x, y, 13, 9, !on, U_LT, U_DK);
    fui_fill(x + 1, y + 1, 11, 7, on ? U_WELL : U_BODY);
    if (on) fui_fill(x + 4, y + 3, 5, 3, U_SEL_LT);
}

static void button(int cx, int y, const char *label, bool selected) {
    int w = fui_text_w(label) + 24;
    if (w < 56) w = 56;
    const int x = cx - w / 2;
    fui_fill(x, y, w, 15, selected ? U_SEL : U_BODY);
    fui_bevel(x, y, w, 15, !selected, selected ? U_SEL_LT : U_LT, U_DK);
    fui_text_center(x, x + w, y + 4, label, selected ? U_WHITE : U_TEXT);
}

static void help_text(int x, int y, const char *s) {
    char line[32];
    while (s && *s) {
        const char *e = strchr(s, '\n');
        const size_t n = e ? (size_t)(e - s) : strlen(s);
        snprintf(line, sizeof(line), "%.*s", (int)n, s);
        if (y + FUI_FONT_H > LY1 - 3) break;
        fui_text(x, y, line, U_DIM);
        y += 10;
        s = e ? e + 1 : nullptr;
    }
}

static void draw_right(const node_t *n) {
    const int x0 = RX0, y0 = LY0 + 4, x1 = RX1, y1 = LY1;
    char buf[32];
    ridge(x0, y0, x1, y1, n->label);
    const int ix = x0 + 10;
    int y = y0 + 12;
    switch (n->kind) {
    case K_INT: {
        const int tx0 = ix, tx1 = x1 - 10, ty = y + 4, kw = 14;
        well(tx0, ty, tx1, ty + 11, U_WELL);
        const int span = tx1 - tx0 - 2 - kw;
        const int v = node_get(n);
        const int kx = tx0 + 1 + (n->hi > n->lo ? span * (v - n->lo) / (n->hi - n->lo) : 0);
        fui_fill(tx0 + 1, ty + 1, kx - tx0 - 1, 9, U_SEL_UNF);
        fui_fill(kx, ty + 1, kw, 9, U_KNOB);
        fui_bevel(kx, ty + 1, kw, 9, true, U_LT, U_DK);
        snprintf(buf, sizeof(buf), "%d", n->lo);
        fui_text(tx0, ty + 15, buf, U_DIM);
        snprintf(buf, sizeof(buf), "%d", n->hi);
        fui_text_right(tx1, ty + 15, buf, U_DIM);
        snprintf(buf, sizeof(buf), "%d", v);
        fui_text_center(tx0, tx1, ty + 15, buf, U_AMBER);
        y = ty + 34;
        break;
    }
    case K_BOOL:
    case K_RADIO: {
        static const char *const bool_opts[] = {"Off", "On"};
        const char *const *opts = n->kind == K_BOOL ? bool_opts : n->opts;
        const int count = n->hi - n->lo + 1;
        const int v = node_get(n);
        for (int i = 0; i < count; i++) {
            if (n->opt_ok && !n->opt_ok(n->lo + i)) continue;
            knob(ix, y, v == n->lo + i);
            fui_text(ix + 20, y + 1, opts[i], v == n->lo + i ? U_WHITE : U_TEXT);
            y += 12;
        }
        y += 6;
        break;
    }
    case K_SUB: {
        const node_t *rows[MAX_ROWS];
        const int c = rows_of(n, rows);
        const int fit = (y1 - 8 - y) / 11;
        for (int i = 0; i < c && i < fit; i++, y += 11) {
            fui_text(ix, y, rows[i]->label, U_TEXT);
            value_text(rows[i], buf, sizeof(buf));
            if (rows[i]->kind != K_SUB) fui_text_right(x1 - 10, y, buf, U_AMBER);
        }
        y += 6;
        break;
    }
    case K_ACTION:
        button((x0 + x1) / 2, y + 2, n->label, true);
        y += 28;
        break;
    }
    help_text(ix, y, n->help);
}

static void draw_status(const node_t *n) {
    well(LX0, SY0, RX1, SY1, U_BODY);
    const char *h = "Up/Dn Move  Enter Open  Esc Close";
    switch (n->kind) {
    case K_INT: h = "Left/Right Adjust  Esc Back"; break;
    case K_BOOL:
    case K_RADIO: h = "Left/Right/Enter Change  Esc Back"; break;
    case K_ACTION: h = "Enter Run  Esc Close"; break;
    default:
        if (depth > 0) h = "Up/Dn Move  Enter Open  Esc Back";
        break;
    }
    fui_text(LX0 + 4, SY0 + 4, status_msg[0] ? status_msg : h, status_msg[0] ? U_AMBER : U_TEXT);
}

static void draw(void) {
    const node_t *cur = stack[depth];
    const node_t *rows[MAX_ROWS];
    const int c = rows_of(cur, rows);
    int *sel = &sel_stack[depth], *top = &top_stack[depth];
    if (*sel >= c) *sel = c - 1;
    if (*sel < *top) *top = *sel;
    if (*sel >= *top + LIST_ROWS) *top = *sel - LIST_ROWS + 1;

    const char *game = fq_game_title();
    window(WX0, WY0, WX1, WY1, "FRANK QUEST SETUP", in_game && game ? game : "ScummVM");

    int x = LX0;
    for (int i = 0; i <= depth; i++) {
        if (i) x = fui_text(x, CRUMB_Y, " > ", U_DIM);
        x = fui_text(x, CRUMB_Y, stack[i]->label, i == depth ? U_TEXT : U_DIM);
    }

    well(LX0, LY0, LX1, LY1, U_WELL);
    char buf[16];
    for (int r = 0; r < LIST_ROWS && *top + r < c; r++) {
        const int i = *top + r;
        const int y = LY0 + 2 + r * ROW_H;
        const bool s = i == *sel;
        if (s) fui_fill(LX0 + 2, y, LX1 - LX0 - 4, ROW_H, U_SEL);
        fui_text_n(LX0 + 5, y + 2, rows[i]->label, 13, s ? U_WHITE : U_TEXT);
        value_text(rows[i], buf, sizeof(buf));
        fui_text_right(LX1 - 6, y + 2, buf, s ? U_WHITE : U_AMBER);
    }
    draw_right(rows[*sel]);
    draw_status(rows[*sel]);
}

static bool confirm(const char *title, const char *text) {
    const int w = 220, h = 66;
    const int x0 = (FUI_W - w) / 2, y0 = (FUI_H - h) / 2;
    bool yes = false;
    fui_key_flush();
    for (;;) {
        window(x0, y0, x0 + w, y0 + h, title, nullptr);
        fui_text_center(x0, x0 + w, y0 + 22, text, U_TEXT);
        button(x0 + 50, y0 + h - 23, "Yes", yes);
        button(x0 + w - 50, y0 + h - 23, "No", !yes);
        fui_present();
        const int k = fui_key(-1);
        if (k == FUI_K_LEFT || k == FUI_K_RIGHT || k == FUI_K_TAB) yes = !yes;
        else if (k == 0x1C) return true;   /* y */
        else if (k == 0x11 || k == FUI_K_ESC) break;   /* n */
        else if (k == FUI_K_ENTER) return yes;
    }
    return false;
}

static void notice(const char *title, const char *line1, const char *line2) {
    const int w = 240, h = 74;
    const int x0 = (FUI_W - w) / 2, y0 = (FUI_H - h) / 2;
    fui_key_flush();
    window(x0, y0, x0 + w, y0 + h, title, nullptr);
    fui_text_center(x0, x0 + w, y0 + 20, line1, U_TEXT);
    if (line2) fui_text_center(x0, x0 + w, y0 + 31, line2, U_TEXT);
    button(x0 + w / 2, y0 + h - 23, "OK", true);
    fui_present();
    fui_key(-1);
}

static void adjust(const node_t *n, int dir) {
    const int v = node_get(n);
    if (n->kind == K_INT) {
        const int nv = clampi(v + dir * (n->step ? n->step : 1), n->lo, n->hi);
        if (nv != v) n->set(nv);
    } else if (n->kind == K_BOOL) {
        n->set(!v);
    } else if (n->kind == K_RADIO) {
        const int span = n->hi - n->lo + 1;
        int nv = v;
        for (int k = 0; k < span; k++) {
            nv = n->lo + ((nv - n->lo + dir) % span + span) % span;
            if (!n->opt_ok || n->opt_ok(nv)) break;
        }
        if (nv != v) n->set(nv);
    }
}

static bool handle_key(int k) {
    const node_t *cur = stack[depth];
    const node_t *rows[MAX_ROWS];
    const int c = rows_of(cur, rows);
    int *sel = &sel_stack[depth];
    const node_t *n = rows[*sel];
    status_msg[0] = 0;
    switch (k) {
    case FUI_K_F12: return false;
    case FUI_K_F11:
        if (g_game()) {
            result = FUI_MENU_LAUNCHER;
            return false;
        }
        break;
    case FUI_K_ESC:
    case FUI_K_BACKSPACE:
        if (depth == 0) return false;
        depth--;
        break;
    case FUI_K_UP: *sel = (*sel + c - 1) % c; break;
    case FUI_K_DOWN: *sel = (*sel + 1) % c; break;
    case FUI_K_PGUP: *sel = 0; break;
    case FUI_K_PGDN: *sel = c - 1; break;
    case FUI_K_HOME: *sel = 0; break;
    case FUI_K_END: *sel = c - 1; break;
    case FUI_K_LEFT:
        if (n->kind == K_INT || n->kind == K_BOOL || n->kind == K_RADIO) adjust(n, -1);
        else if (depth > 0) depth--;
        break;
    case FUI_K_RIGHT:
    case FUI_K_ENTER:
    case FUI_K_SPACE:
        if (n->kind == K_SUB && depth + 1 < MAX_DEPTH) {
            stack[++depth] = n;
            sel_stack[depth] = top_stack[depth] = 0;
        } else if (n->kind == K_ACTION) {
            if (k != FUI_K_RIGHT) n->run();
        } else if (n->kind != K_INT || k == FUI_K_RIGHT) {
            adjust(n, +1);
        }
        break;
    default:
        if (k >= 0x04 && k <= 0x1D) {   /* a letter: the next row starting with it */
            const char ch = (char)('A' + k - 0x04);
            for (int i = 1; i <= c; i++) {
                const int j = (*sel + i) % c;
                char f = rows[j]->label[0];
                if (f >= 'a' && f <= 'z') f = (char)(f - 32);
                if (f == ch) {
                    *sel = j;
                    break;
                }
            }
        }
        break;
    }
    return !close_now;
}

/* the picture around the window: its pixels in 240..255 to the nearest
 * colour below 240 */
static void remap_backdrop(const uint8_t *pal) {
    uint8_t map[16];
    for (int u = 0; u < 16; u++) {
        const uint8_t *c = pal + (240 + u) * 3;
        int best = 0, bd = 1 << 30;
        for (int j = 0; j < 240; j++) {
            const uint8_t *d = pal + j * 3;
            const int dr = c[0] - d[0], dg = c[1] - d[1], db = c[2] - d[2];
            const int dist = dr * dr + dg * dg + db * db;
            if (dist < bd) {
                bd = dist;
                best = j;
            }
        }
        map[u] = (uint8_t)best;
    }
    uint8_t *fb = fui_back();
    for (int i = 0; i < FUI_W * FUI_H; i++)
        if (fb[i] >= 240) fb[i] = map[fb[i] - 240];
}

int fui_settings(bool over_game) {
    in_game = over_game;
    result = FUI_MENU_RESUME;
    close_now = false;
    status_msg[0] = 0;
    depth = 0;
    stack[0] = &root;
    sel_stack[0] = top_stack[0] = 0;

    if (in_game && g_engine) g_engine->pauseEngine(true);
    fui_sync_back();
    uint8_t pal[768];
    memcpy(pal, fq_video_palette(), sizeof(pal));
    remap_backdrop(pal);
    for (int i = 0; i < 16; i++) fui_pal((uint8_t)(240 + i), ui_rgb[i]);
    fui_dirty_all();
    fui_key_flush();

    for (;;) {
        draw();
        fui_present();
        if (!handle_key(fui_key(-1))) break;
    }
    fui_key_flush();
    if (in_game && g_engine) {
        g_engine->pauseEngine(false);
        fq_osys_redraw();
    } else {
        /* the launcher: its palette back */
        for (int i = 240; i < 256; i++) fui_pal((uint8_t)i, (uint32_t)pal[i * 3] << 16 | pal[i * 3 + 1] << 8 | pal[i * 3 + 2]);
    }
    return result;
}
