/*
 * FRANK Quest - the platform under ScummVM, on frank-sdk.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Core 0: ScummVM (the engines, the launcher, the menus), USB host, PS/2,
 * the SD card. Core 1: the video output's interrupt (frank-sdk: HDMI, VGA
 * or composite) and, between its interrupts, the sound mix (ScummVM's mixer,
 * fq_sound.c).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FQ_W 320
#define FQ_H 240

/* ---- fq_heap.c ---- */

void fq_heap_session(bool game_running);  /* allocations go to the game's heap */
void fq_heap_game_reset(void);            /* the game's heap made anew */
void *fq_sram_malloc(size_t n);
void *fq_persist_malloc(size_t n);
size_t fq_heap_game_free(void);

/* ---- fq_lock.c: a recursive lock for both cores, interrupts never masked ---- */

typedef struct {
    volatile int32_t owner;   /* the core holding it, -1: free */
    volatile uint32_t depth;
} fq_rlock_t;
void fq_rlock_init(fq_rlock_t *l);
void fq_rlock_enter(fq_rlock_t *l);
bool fq_rlock_try(fq_rlock_t *l);
void fq_rlock_exit(fq_rlock_t *l);

/* ---- fq_video.c: two 320x240 SRAM frame buffers, flipped at vblank ---- */

void fq_video_init(void);                 /* core 0, before core 1 starts */
void fq_core1_main(void);                 /* core 1: the output and the sound */
uint8_t *fq_video_back(void);             /* the hidden buffer */
uint8_t *fq_video_front(void);            /* the buffer on screen */
/* stage 256 RGB triplets: shown with the next flip */
void fq_video_set_palette(const uint8_t *rgb);
void fq_video_set_entry(uint8_t i, uint32_t rgb888);
const uint8_t *fq_video_palette(void);    /* the palette on screen */
/* show the back buffer (and a staged palette) from the next vblank */
void fq_video_flip(void);
/* wait until the last flip happened: the back buffer is free to draw into */
void fq_video_wait_flip(void);
bool fq_video_flip_pending(void);
uint32_t fq_video_frames(void);           /* vblanks so far */
void fq_video_wait_vsync(void);

/* ---- fq_sound.c: ScummVM's mixer on core 1, into frank-sdk's ring ---- */

typedef void (*fq_mix_fn)(void *ctx, int16_t *stereo, int frames);
void fq_sound_init(void);                 /* core 0: the output (the settings') */
int fq_sound_rate(void);                  /* the mixer's rate */
void fq_sound_set_mixer(fq_mix_fn fn, void *ctx);  /* NULL: silence; returns once core 1 left the old one */
void fq_sound_core1(void);                /* core 1's loop */
void fq_sound_tone(int seconds);
const char *fq_sound_output(void);
uint32_t fq_sound_busy_pct(void);         /* core 1's time in the mixer, % */
int fq_sound_switch(int out);             /* FQ_AUDIO_*: the output, at once (core 0) */

/* ---- fq_input.c: keyboards, mice, pads, console keys ---- */

enum {
    FQ_EV_NONE, FQ_EV_KEYDOWN, FQ_EV_KEYUP, FQ_EV_MOUSEMOVE,
    FQ_EV_LDOWN, FQ_EV_LUP, FQ_EV_RDOWN, FQ_EV_RUP, FQ_EV_MDOWN, FQ_EV_MUP,
    FQ_EV_WHEELUP, FQ_EV_WHEELDOWN,
};
#define FQ_MOD_SHIFT 1
#define FQ_MOD_CTRL 2
#define FQ_MOD_ALT 4
typedef struct {
    uint8_t type;
    uint8_t hid;        /* HID usage (keys) */
    uint8_t mods;       /* FQ_MOD_* */
    uint16_t ascii;
    int16_t x, y;       /* the pointer, in the game's pixels */
} fq_event_t;

void fq_input_init(void);
void fq_input_poll(void);                 /* each pass of the main loop: USB, PS/2, console */
bool fq_input_next(fq_event_t *ev);
void fq_input_flush(void);
void fq_input_set_bounds(int w, int h);   /* the pointer's range */
void fq_input_warp(int x, int y);
void fq_input_pointer(int *x, int *y);
uint16_t fq_hid_ascii(uint8_t hid, uint8_t mods);
bool fq_input_any_key(void);              /* a key or button went down since the last call */

/* ---- fq_cfg.c: /quest/frank-quest.ini ---- */

enum { FQ_AUDIO_AUTO = 0, FQ_AUDIO_HDMI, FQ_AUDIO_I2S, FQ_AUDIO_PWM, FQ_AUDIO_SPEAKER, FQ_AUDIO_HEADPHONES,
       FQ_AUDIO_HAT, FQ_AUDIO_COUNT };
extern const char *const fq_audio_names[FQ_AUDIO_COUNT];

typedef struct {
    int audio;            /* FQ_AUDIO_*, from the next start */
    int volume;           /* master, 0..16 */
    int music, sfx, speech;  /* ScummVM's 0..255 */
    int subtitles;        /* 0/1 */
    int talkspeed;        /* 0..255 */
    int mouse_speed;      /* 1..10 */
    int pad_speed;        /* 1..10 */
    int show_fps;         /* 0/1 */
    int mix_rate;         /* 22050 or 44100, from the next start */
    int cpu_mhz;          /* 0: the build's; 252/378/504 from the next start */
    int skip_welcome;     /* 0/1 */
    char last_game[48];   /* the directory chosen last */
} fq_cfg_t;

extern fq_cfg_t fq_cfg;
void fq_cfg_load(void);
bool fq_cfg_save(void);
bool fq_cfg_boot_clocks(void);            /* after the SD is mounted, before the video: true if the clock moved */

/* ---- fq_shot.c: the screen over the console ---- */

void fq_shot_init(void);

/* ---- fq_main.cpp ---- */

void fq_service(void);                    /* the watchdog, the console: from any wait */
extern volatile bool fq_scripted_keys;    /* keys came over the console */

#ifdef __cplusplus
}
#endif
