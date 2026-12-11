/*
 * FRANK Quest - the welcome screen and the game launcher, in the look of the
 * adventure games they start: a night over Daventry and Melee Island (a
 * castle on its hill, palm trees, the sea under the moon), the title in the
 * gold of the old title screens, and a framed dialog in the Sierra manner
 * holding the boot log, then the list of games, each tagged with its engine
 * (SCUMM, SCI, AGI, GOB, KYRA). The stars twinkle and the sea glitters by
 * palette cycling, as in those games: nothing is redrawn for it.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Every change is drawn into the hidden buffer and shown at vblank
 * (fui_present). Nothing here comes from a game: the screen is up before the
 * SD card is.
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "font6x8.h"
#include "fq_platform.h"
#include "frank/audio.h"
#include "frank/input.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "fui.h"
#include "hardware/clocks.h"
#include "hardware/structs/qmi.h"
#include "pico/stdlib.h"

#ifndef FQ_VERSION
#define FQ_VERSION "?"
#endif

/* palette: the UI's colours, the sky's gradient and the animated entries */
enum {
    C_BLACK = 0, C_TEXT, C_HI, C_ERR, C_DIM, C_PANEL, C_GOLD_LT, C_GOLD, C_GOLD_DK, C_ERRBAR,
    C_WHITE, C_SELTXT, C_SHADOW, C_PANEL_LT,
    C_TAG_SCUMM, C_TAG_SCI, C_TAG_AGI, C_TAG_GOB, C_TAG_KYRA,
    C_HILL_FAR, C_HILL_MID, C_SIL, C_MOON, C_MOON_DK, C_WINDOW,
    C_STAR = 32,     /* 4 twinkling groups */
    C_SEA = 40,      /* 6 glittering steps */
    C_SKY = 48,      /* 16 steps, top to horizon */
    C_TITLE = 64,    /* 8 steps */
    C_SEL = 72,      /* 8 steps: the selection bar */
};

/* layout (320x240) */
#define TITLE_Y 6
#define SUB_Y 36
#define PX0 14
#define PY0 58
#define PX1 306
#define PY1 194
#define TX0 (PX0 + 10)
#define TX1 (PX1 - 10)
#define HEAD_Y (PY0 + 7)
#define LIST_Y (PY0 + 20)
#define ROW_H 10
#define LIST_ROWS 9
#define HINT_Y (PY1 - 13)
#define LOG_Y (PY0 + 8)
#define LOG_ROWS 13
#define LOG_COLS ((TX1 - TX0) / FUI_FONT_W)
#define HORIZON 210
#define SEA_Y 222
#define FOOT_Y 200

static void ramp(uint8_t base, int n, const uint32_t *stops, int nstops) {
    for (int i = 0; i < n; i++) {
        const int pos = i * (nstops - 1) * 256 / (n - 1), k = pos >> 8, f = pos & 255;
        const uint32_t a = stops[k], b = stops[k + 1 < nstops ? k + 1 : k];
        uint32_t rgb = 0;
        for (int sh = 0; sh <= 16; sh += 8) {
            const int ca = (int)(a >> sh & 255), cb = (int)(b >> sh & 255);
            rgb |= (uint32_t)(ca + (cb - ca) * f / 256) << sh;
        }
        fui_pal((uint8_t)(base + i), rgb);
    }
}

static void palette(void) {
    static const uint32_t base[] = {
        [C_BLACK] = 0x000000,     [C_TEXT] = 0xE8DCC0,     [C_HI] = 0xFFD860,    [C_ERR] = 0xFF5040,
        [C_DIM] = 0x9088A8,       [C_PANEL] = 0x0C0A22,    [C_GOLD_LT] = 0xFFE89A, [C_GOLD] = 0xC8902C,
        [C_GOLD_DK] = 0x5A3810,   [C_ERRBAR] = 0x8C1408,   [C_WHITE] = 0xFFFFFF, [C_SELTXT] = 0x1A0C00,
        [C_SHADOW] = 0x1A0A30,    [C_PANEL_LT] = 0x1C1838,
        [C_TAG_SCUMM] = 0x7AD06A, [C_TAG_SCI] = 0xFF8A58,  [C_TAG_AGI] = 0x60C8FF, [C_TAG_GOB] = 0xF0D040,
        [C_TAG_KYRA] = 0xC898FF,
        [C_HILL_FAR] = 0x2C1648,  [C_HILL_MID] = 0x180C2C, [C_SIL] = 0x07040E,   [C_MOON] = 0xFFF4D0,
        [C_MOON_DK] = 0xD8C8A0,   [C_WINDOW] = 0xFFC040,
    };
    for (unsigned i = 0; i < sizeof(base) / sizeof(base[0]); i++) fui_pal((uint8_t)i, base[i]);
    static const uint32_t sky[] = {0x05031A, 0x120A38, 0x2A1458, 0x5A2462, 0x9A3A5A};
    ramp(C_SKY, 16, sky, 5);
    static const uint32_t title[] = {0xFFF8C0, 0xFFD848, 0xE89418, 0x9C4A08};
    ramp(C_TITLE, 8, title, 4);
    static const uint32_t sel[] = {0xFFE890, 0xF0B040, 0xC07010, 0x804008};
    ramp(C_SEL, 8, sel, 4);
    for (int i = 0; i < 4; i++) fui_pal((uint8_t)(C_STAR + i), 0xC0C0D8);
    static const uint32_t sea[] = {0x0A1030, 0x142050, 0x283C78};
    ramp(C_SEA, 6, sea, 3);
}

/* ---- the scene: the same pixel for the same place every time ---- */

static uint32_t hash2(int x, int y) {
    uint32_t h = (uint32_t)x * 0x8DA6B343u ^ (uint32_t)y * 0xD8163841u;
    h ^= h >> 13;
    h *= 0x85EBCA6Bu;
    return h ^ (h >> 16);
}

/* the hills' heights at x: far, then near (a smooth sum of sines, by table) */
static int tri(int x, int period, int amp) {
    int t = x % period;
    if (t < 0) t += period;
    t = t < period / 2 ? t : period - t;
    return t * amp * 2 / period;
}

static int hill_far(int x) { return HORIZON - 10 + tri(x + 30, 120, 12) + tri(x, 47, 4); }
/* the near hill: the castle's, sloping down to the sea at x 150 */
static int hill_near(int x) { return 222 + tri(x + 60, 150, 8) + (x > 110 ? (x - 110) / 2 : 0); }

/* the castle: on the near hill at the left */
static bool castle(int x, int y) {
    const int base = hill_near(36) + 2;
    x += 34;   /* drawn for x 42..98, shown at 8..64 */
    /* the keep and two towers with battlements, a thin tower with a spire */
    if (x >= 50 && x < 90 && y >= base - 30 && y < base) return !(y < base - 26 && ((x - 50) / 4) % 2);
    if (x >= 42 && x < 54 && y >= base - 42 && y < base) return !(y < base - 38 && ((x - 42) / 3) % 2);
    if (x >= 86 && x < 98 && y >= base - 40 && y < base) return !(y < base - 36 && ((x - 86) / 3) % 2);
    if (x >= 64 && x < 72 && y >= base - 50 && y < base) return true;
    if (y >= base - 62 && y < base - 50) {   /* the spire */
        const int half = (y - (base - 62)) * 5 / 12;
        return x >= 68 - half && x < 68 + half;
    }
    if (x == 68 && y >= base - 70 && y < base - 62) return true;   /* its flag pole */
    if (x > 68 && x < 75 && y >= base - 70 && y < base - 66) return true;
    return false;
}

static bool castle_window(int x, int y) {
    const int base = hill_near(36) + 2;
    x += 34;
    return (x == 46 || x == 49) && (y == base - 30 || y == base - 29) ? true
         : (x >= 58 && x < 60 && y >= base - 20 && y < base - 17) ? true
         : (x >= 79 && x < 81 && y >= base - 20 && y < base - 17) ? true
         : (x == 91 && y >= base - 28 && y < base - 26);
}

/* palm trees at the right: a leaning trunk and fronds */
static bool palm(int x, int y, int bx, int by, int lean) {
    const int h = 34;
    if (y <= by && y > by - h) {
        const int t = by - y;
        const int cx = bx + lean * t * t / (h * h);
        if (x >= cx - 1 && x <= cx + 1 - (t > 30)) return true;
    }
    const int tx = bx + lean, ty = by - h;
    for (int f = 0; f < 6; f++) {
        static const int8_t dir[6][2] = {{-16, 2}, {-11, -6}, {0, -9}, {11, -6}, {16, 3}, {6, 6}};
        for (int s = 1; s <= 12; s++) {
            const int fx = tx + dir[f][0] * s / 12, fy = ty + dir[f][1] * s / 12 + s * s / 30;
            const int w = s < 9 ? 1 : 0;
            if (x >= fx - w && x <= fx + w && y >= fy && y <= fy + 1) return true;
        }
    }
    return false;
}

static const uint8_t bayer4[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

static uint8_t scene(int x, int y) {
    /* the moon, cratered */
    const int mx = x - 294, my = y - 40, md = mx * mx + my * my;
    if (md <= 13 * 13) {
        if (((mx + 4) * (mx + 4) + (my - 3) * (my - 3) < 10) || ((mx - 5) * (mx - 5) + (my + 4) * (my + 4) < 6) ||
            ((mx - 2) * (mx - 2) + (my - 7) * (my - 7) < 4))
            return C_MOON_DK;
        return C_MOON;
    }
    if (x >= 6 && x < 66 && y >= 150 && castle(x, y)) return castle_window(x, y) ? C_WINDOW : C_SIL;
    if (x >= 240 && y >= 180 &&
        (palm(x, y, 266, 240, 10) || palm(x, y, 288, 242, -8) || palm(x, y, 310, 240, 6)))
        return C_SIL;
    if (y >= hill_near(x) && x < 160) return C_SIL;
    if (y >= SEA_Y) {
        /* the sea, the moon's path on it glittering */
        const int d = y - SEA_Y, half = 6 + d;   /* the moon's path widens towards us */
        if (!(d % 3) && x > 294 - half && x < 294 + half && (hash2(x / 2, y) & 3) == 0)
            return (uint8_t)(C_SEA + 3 + (int)(hash2(x, y) % 3));
        return (uint8_t)(C_SEA + d * 3 / (FUI_H - SEA_Y + 1));
    }
    if (y >= hill_far(x)) return y >= hill_far(x) + 10 ? C_HILL_MID : C_HILL_FAR;
    /* the sky: 16 steps, ordered dither between them; the stars */
    const int pos = y * 15 * 16 / HORIZON;   /* 1/16 steps */
    int step = pos >> 4;
    if ((pos & 15) > bayer4[y & 3][x & 3]) step++;
    if (step > 15) step = 15;
    const uint32_t h = hash2(x, y);
    if (y < HORIZON - 60 && (h & 0x1FF) == 0) return (uint8_t)(C_STAR + (h >> 9 & 3));
    return (uint8_t)(C_SKY + step);
}

static void scene_fill(int x0, int y0, int x1, int y1) {
    uint8_t *fb = fui_back();
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) fb[y * FUI_W + x] = scene(x, y);
    fui_dirty(x0, y0, x1 - x0, y1 - y0);
}

/* the title: 3x, bold, gold, outlined, with a shadow */
#define T_SCALE 3
static bool title_bit(const char *s, int n, int tx, int ty) {
    if (ty < 0 || ty >= 8 * T_SCALE) return false;
    for (int dx = 0; dx <= 1; dx++) {
        const int x = tx - dx;
        if (x < 0 || x >= n * 6 * T_SCALE) continue;
        const int ci = x / (6 * T_SCALE), k = (x % (6 * T_SCALE)) / T_SCALE;
        const uint8_t *g = font6x8[(unsigned char)s[ci] - 32];
        if (g[ty / T_SCALE] & (0x80 >> k)) return true;
    }
    return false;
}

static void title(const char *s) {
    uint8_t *fb = fui_back();
    const int n = (int)strlen(s), tw = n * 6 * T_SCALE + 1, th = 7 * T_SCALE;
    const int x0 = (FUI_W - tw) / 2;
    for (int ty = -2; ty < th + 4; ty++)
        for (int tx = -2; tx < tw + 4; tx++) {
            const int x = x0 + tx, y = TITLE_Y + ty;
            if ((unsigned)x >= FUI_W || (unsigned)y >= FUI_H) continue;
            if (title_bit(s, n, tx, ty)) {
                fb[y * FUI_W + x] = (uint8_t)(C_TITLE + ty * 8 / th);
                continue;
            }
            bool edge = false;
            for (int dy = -1; dy <= 1 && !edge; dy++)
                for (int dx = -1; dx <= 1 && !edge; dx++)
                    if (title_bit(s, n, tx + dx, ty + dy)) edge = true;
            if (edge) fb[y * FUI_W + x] = C_BLACK;
            else if (title_bit(s, n, tx - 3, ty - 3)) fb[y * FUI_W + x] = C_SHADOW;
        }
    fui_dirty(x0 - 2, TITLE_Y - 2, tw + 6, th + 6);
}

/* the dialog: a double gold frame round a dark night-blue field */
static void panel(void) {
    fui_fill(PX0 + 3, PY0 + 3, PX1 - PX0, PY1 - PY0, C_SHADOW);   /* its shadow */
    fui_fill(PX0, PY0, PX1 - PX0, PY1 - PY0, C_PANEL);
    fui_bevel(PX0, PY0, PX1 - PX0, PY1 - PY0, true, C_GOLD_LT, C_GOLD_DK);
    fui_bevel(PX0 + 1, PY0 + 1, PX1 - PX0 - 2, PY1 - PY0 - 2, true, C_GOLD, C_GOLD_DK);
    fui_bevel(PX0 + 3, PY0 + 3, PX1 - PX0 - 6, PY1 - PY0 - 6, false, C_GOLD, C_GOLD_DK);
    /* corner studs */
    static const int cx[4] = {PX0 + 1, PX1 - 4, PX0 + 1, PX1 - 4}, cy[4] = {PY0 + 1, PY0 + 1, PY1 - 4, PY1 - 4};
    for (int i = 0; i < 4; i++) {
        fui_fill(cx[i], cy[i], 3, 3, C_GOLD);
        fui_px(cx[i], cy[i], C_GOLD_LT);
    }
}

static const char *foot_hint;

static void footer(void) {
    char line[64];
    if (foot_hint) {
        fui_text_outlined((FUI_W - fui_text_w(foot_hint)) / 2, FOOT_Y, foot_hint, C_HI, C_BLACK);
    } else {
        const unsigned sys = (unsigned)(clock_get_hz(clk_sys) / 1000000);
        const unsigned m1 = (qmi_hw->m[1].timing & QMI_M1_TIMING_CLKDIV_BITS) >> QMI_M1_TIMING_CLKDIV_LSB;
        const unsigned m0 = (qmi_hw->m[0].timing & QMI_M0_TIMING_CLKDIV_BITS) >> QMI_M0_TIMING_CLKDIV_LSB;
        char snd[12];
        const char *a = frank_audio_name();
        int i = 0;
        for (; a[i] && i < 11; i++) snd[i] = (char)(a[i] >= 'a' && a[i] <= 'z' ? a[i] - 32 : a[i]);
        snd[i] = 0;
#if FRANK_VIDEO_OUT_VGA
        const char *vid = "VGA";
#elif FRANK_VIDEO_OUT_COMPOSITE
        const char *vid = "TV";
#elif FRANK_VIDEO_HDMI_MURM
        const char *vid = "DVI";
#else
        const char *vid = !frank_video_dvi_forced() && !strcmp(a, "hdmi") ? "HDMI" : "DVI";
#endif
        snprintf(line, sizeof(line), "%s %s  CPU %u  PSRAM %u  FLASH %u  %s", FQ_BOARD_ID, vid, sys,
                 m1 ? sys / m1 : 0, m0 ? sys / m0 : 0, strcmp(snd, "NONE") ? snd : "");
        fui_text_outlined((FUI_W - fui_text_w(line)) / 2, FOOT_Y, line, C_DIM, C_BLACK);
    }
    static const char *const l2 = "Port (c) 2026 Mikhail Matveev";
    static const char *const l3 = "github.com/rh1tech/frank-quest";
    fui_text_outlined((FUI_W - fui_text_w(l2)) / 2, FOOT_Y + 12, l2, C_TEXT, C_BLACK);
    fui_text_outlined((FUI_W - fui_text_w(l3)) / 2, FOOT_Y + 24, l3, C_HI, C_BLACK);
}

static void screen(const char *hint) {
    fui_dirty_all();
    palette();
    scene_fill(0, 0, FUI_W, FUI_H);
    title("FRANK QUEST");
    char sub[64];
    snprintf(sub, sizeof(sub), "ScummVM for RP2350 - frank-quest %s", FQ_VERSION);
    fui_text_outlined((FUI_W - fui_text_w(sub)) / 2, SUB_Y, sub, C_TEXT, C_BLACK);
    static const char *const engines = "SCUMM  SCI  AGI  GOB  KYRA";
    fui_text_outlined((FUI_W - fui_text_w(engines)) / 2, SUB_Y + 10, engines, C_DIM, C_BLACK);
    panel();
    foot_hint = hint;
    footer();
}

/* ---- the animation: palette cycling, once a frame ---- */

static uint32_t anim_frame;

static void animate(void) {
    anim_frame++;
    /* four groups of stars, each its own slow twinkle */
    for (int g = 0; g < 4; g++) {
        const int t = (int)((anim_frame + (uint32_t)g * 37) % 120);
        const int b = t < 60 ? t : 120 - t;               /* 0..60 */
        const int v = 110 + b * 145 / 60;
        fui_pal((uint8_t)(C_STAR + g), (uint32_t)(v * 0x010000 + v * 0x000100 + (v < 200 ? v + 30 : 255)));
    }
    /* the moon's path: three glitter steps rotating */
    if (anim_frame % 6 == 0) {
        static const uint32_t glit[3] = {0x6070B0, 0xA8B0E0, 0xF0F0FF};
        const int k = (int)(anim_frame / 6 % 3);
        for (int i = 0; i < 3; i++) fui_pal((uint8_t)(C_SEA + 3 + i), glit[(i + k) % 3]);
    }
}

/* ---- the log in the welcome panel ---- */

static bool log_on;
static int log_row, log_col;

static void log_scroll(void) {
    uint8_t *fb = fui_back();
    for (int y = LOG_Y; y < LOG_Y + (LOG_ROWS - 1) * 9; y++)
        memcpy(fb + y * FUI_W + TX0, fb + (y + 9) * FUI_W + TX0, (size_t)(TX1 - TX0));
    fui_fill(TX0, LOG_Y + (LOG_ROWS - 1) * 9, TX1 - TX0, 9, C_PANEL);
    fui_dirty(TX0, LOG_Y, TX1 - TX0, LOG_ROWS * 9);
    log_row = LOG_ROWS - 1;
}

static void log_newline(void) {
    log_col = 0;
    if (++log_row >= LOG_ROWS) log_scroll();
}

static void log_vprint(uint8_t c, const char *fmt, va_list ap) {
    char buf[200];
    vsnprintf(buf, sizeof(buf), fmt, ap);
    printf("%s", buf);
    if (!log_on) return;
    for (const char *s = buf; *s;) {
        if (*s == '\n') {
            log_newline();
            s++;
            continue;
        }
        /* word wrap */
        int n = 0;
        while (s[n] && s[n] != ' ' && s[n] != '\n') n++;
        if (n == 0) {   /* a space */
            if (log_col < LOG_COLS) log_col++;
            s++;
            continue;
        }
        if (log_col > 0 && log_col + n > LOG_COLS) log_newline();
        while (n--) {
            if (log_col >= LOG_COLS) log_newline();
            char ch[2] = {*s++, 0};
            fui_text(TX0 + log_col * FUI_FONT_W, LOG_Y + log_row * 9, ch, c);
            log_col++;
        }
    }
    fui_present();
}

void fui_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_vprint(C_TEXT, fmt, ap);
    va_end(ap);
}

void fui_log_hi(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_vprint(C_HI, fmt, ap);
    va_end(ap);
}

void fui_log_err(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_vprint(C_ERR, fmt, ap);
    va_end(ap);
}

/* DEL held at power-on, or pressed on the welcome screen or the list
 * (frank-idtech1's): plain DVI for a monitor that shows nothing since the
 * sound went to HDMI. DVI and no HDMI sound for this boot, the sound to the
 * board's DAC (or PWM) in frank-quest.ini, so the next boots start so too.
 * k: a key from fui_key, or -1 (then the keys held are looked at). True when
 * it switched now. */
static void footer(void);
static bool del_dvi(int k) {
#if !FRANK_VIDEO_OUT_VGA && !FRANK_VIDEO_OUT_COMPOSITE
    if (frank_video_dvi_forced()) return false;
    if (k != FUI_K_DEL && !frank_input_key_held(0x4C) && !frank_input_key_held(0x63)) return false;
    frank_video_force_dvi();
    if (fq_cfg.audio == FQ_AUDIO_AUTO || fq_cfg.audio == FQ_AUDIO_HDMI) {
        fq_cfg.audio = frank_audio_available(FRANK_AUDIO_I2S) ? FQ_AUDIO_I2S : FQ_AUDIO_PWM;
        fq_sound_switch(fq_cfg.audio);
        fq_cfg_save();
    }
    printf("frank-quest: DEL: DVI, the sound to %s\n", frank_audio_name());
    scene_fill(0, FOOT_Y - 1, FUI_W, FUI_FONT_H + 2);
    footer();
    return true;
#else
    (void)k;
    return false;
#endif
}

static uint32_t welcome_us;

void fui_welcome(void) {
    screen(NULL);
    log_on = true;
    log_row = log_col = 0;
    fui_present();
    welcome_us = time_us_32();
}

void fui_welcome_hold(int min_ms) {
    /* the footer again: the sound output is known now */
    scene_fill(0, FOOT_Y - 1, FUI_W, FUI_FONT_H + 2);
    footer();
    fui_key_flush();
    del_dvi(-1);   /* DEL held at power-on */
    while ((int)((time_us_32() - welcome_us) / 1000) < min_ms) {
        animate();
        fui_present();
        const int k = fui_key(0);
        if (k == FUI_K_DEL) del_dvi(k);
        else if (k >= 0) break;
    }
    log_on = false;
}

/* ---- the launcher ---- */

static uint8_t tag_colour(const char *tag) {
    if (!strcmp(tag, "SCUMM")) return C_TAG_SCUMM;
    if (!strcmp(tag, "SCI")) return C_TAG_SCI;
    if (!strcmp(tag, "AGI")) return C_TAG_AGI;
    if (!strcmp(tag, "GOB")) return C_TAG_GOB;
    return C_TAG_KYRA;
}

static void hint(const char *s, uint8_t c) {
    fui_fill(TX0, HINT_Y, TX1 - TX0, FUI_FONT_H, C_PANEL);
    fui_text_center(TX0, TX1, HINT_Y, s, c);
}

static void separator(int y) {
    fui_fill(TX0, y, TX1 - TX0, 1, C_GOLD_DK);
    fui_fill(TX0, y + 1, TX1 - TX0, 1, C_PANEL_LT);
}

#define NAME_X (TX0 + 10)
#define NAME_CHARS 36

static void draw_row(const fui_game_t *g, int row, bool selected, int arrow) {
    const int y = LIST_Y + row * ROW_H;
    if (selected && g) {
        /* the bar: the gold ramp down its height */
        for (int r = 0; r < ROW_H; r++) fui_fill(TX0 - 2, y + r, TX1 - TX0 + 4, 1, (uint8_t)(C_SEL + r * 8 / ROW_H));
    } else {
        fui_fill(TX0 - 2, y, TX1 - TX0 + 4, ROW_H, C_PANEL);
    }
    if (g) {
        if (selected) fui_text(TX0, y + 1, ">", C_SELTXT);
        fui_text_n(NAME_X, y + 1, g->name, NAME_CHARS, selected ? C_SELTXT : C_TEXT);
        fui_text_right(TX1 - 8, y + 1, g->tag, selected ? C_SELTXT : tag_colour(g->tag));
    }
    if (arrow) fui_text(TX1 - 5, y + 1, arrow < 0 ? "^" : "v", selected ? C_SELTXT : C_HI);
}

static int row_arrow(int r, int top, int n) {
    if (r == 0 && top > 0) return -1;
    if (r == LIST_ROWS - 1 && top + LIST_ROWS < n) return 1;
    return 0;
}

static void draw_list(const fui_game_t *games, int n, int sel, int top) {
    for (int r = 0; r < LIST_ROWS; r++) {
        const int i = top + r;
        draw_row(i < n ? &games[i] : NULL, r, i == sel, row_arrow(r, top, n));
    }
}

static void launcher_frame(int n) {
    screen(NULL);
    char head[32];
    snprintf(head, sizeof(head), "%d GAME%s", n, n == 1 ? "" : "S");
    fui_text(TX0, HEAD_Y, "CHOOSE YOUR ADVENTURE", C_HI);
    fui_text_right(TX1, HEAD_Y, head, C_DIM);
    separator(HEAD_Y + 10);
    separator(HINT_Y - 4);
}

#define LAUNCHER_HINT "Up/Down: select  Enter: play  F12: setup"
#define RESUME_HINT "Enter: play  Esc: back to the game"

int fui_launcher(const fui_game_t *games, int n, int sel, bool can_resume) {
    const char *const hint_text = can_resume ? RESUME_HINT : LAUNCHER_HINT;
    if (sel < 0 || sel >= n) sel = 0;
    int top = sel >= LIST_ROWS ? sel - LIST_ROWS + 1 : 0;
    launcher_frame(n);
    draw_list(games, n, sel, top);
    hint(hint_text, C_DIM);
    fui_present();
    fui_key_flush();
    for (;;) {
        animate();
        fui_present();
        int k;
        bool go = false;
        while ((k = fui_key(0)) >= 0) {
            const int old_sel = sel, old_top = top;
            if (k == FUI_K_DEL) {
                if (del_dvi(k)) hint("DEL: DVI, the sound to the board's DAC", C_HI);
                continue;
            }
            if (can_resume && (k == FUI_K_ESC || k == FUI_K_F11)) return -1;
            if (k == FUI_K_F12) {
                fui_settings(false);
                launcher_frame(n);
                draw_list(games, n, sel, top);
                hint(hint_text, C_DIM);
                fui_key_flush();
                break;
            }
            if (k == FUI_K_UP) sel = (sel + n - 1) % n;
            else if (k == FUI_K_DOWN) sel = (sel + 1) % n;
            else if (k == FUI_K_PGUP) sel = sel > LIST_ROWS ? sel - LIST_ROWS : 0;
            else if (k == FUI_K_PGDN) sel = sel + LIST_ROWS < n ? sel + LIST_ROWS : n - 1;
            else if (k == FUI_K_HOME) sel = 0;
            else if (k == FUI_K_END) sel = n - 1;
            else if (k == FUI_K_ENTER || k == FUI_K_SPACE) go = true;
            else if (k >= 0x04 && k <= 0x1D) {   /* a letter: the next game starting with it */
                const char ch = (char)('A' + k - 0x04);
                for (int j = 1; j <= n; j++) {
                    const int i = (sel + j) % n;
                    const char c0 = games[i].name[0];
                    if (c0 == ch || c0 == ch + 32) {
                        sel = i;
                        break;
                    }
                }
            }
            if (go) break;
            if (sel < top) top = sel;
            if (sel >= top + LIST_ROWS) top = sel - LIST_ROWS + 1;
            if (top != old_top) {
                draw_list(games, n, sel, top);
            } else if (sel != old_sel) {
                draw_row(&games[old_sel], old_sel - top, false, row_arrow(old_sel - top, top, n));
                draw_row(&games[sel], sel - top, true, row_arrow(sel - top, top, n));
            }
        }
        if (go) {
            fui_loading(games[sel].name);
            return sel;
        }
    }
}

void fui_loading(const char *name) {
    char msg[64];
    snprintf(msg, sizeof(msg), "Loading %.40s...", name);
    hint(msg, C_HI);
    fui_present();
}

void fui_error(const char *t, const char *line1, const char *line2) {
    screen("Press any key");
    fui_fill(TX0, LIST_Y, TX1 - TX0, 12, C_ERRBAR);
    fui_fill(TX0, LIST_Y, TX1 - TX0, 1, C_ERR);
    fui_text_center(TX0, TX1, LIST_Y + 3, t, C_WHITE);
    if (line1) fui_text_center(TX0, TX1, LIST_Y + 24, line1, C_TEXT);
    if (line2) fui_text_center(TX0, TX1, LIST_Y + 35, line2, C_TEXT);
    fui_present();
    fui_key_flush();
    for (;;) {
        animate();
        fui_present();
        if (fui_key(0) >= 0) return;
    }
}
