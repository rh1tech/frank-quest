/*
 * FRANK Quest - sound out, on frank-sdk's audio (frank/audio.h: HDMI, the
 * board's I2S DAC or codec, PWM; one ring of 16-bit stereo frames, L | R << 16,
 * drained by the output at 44.1 kHz).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ScummVM's mixer (Audio::MixerImpl, with every engine's synthesisers: the
 * OPL emulators, iMUSE, the digital streams) runs on core 1 between the
 * video interrupts, frank-carma's way: core 0 never waits for it, a slow
 * game frame does not starve the sound. The mix is at 22050 Hz (the
 * settings' "mixer rate"; most of these games' sounds are 22 kHz or less,
 * and the OPL emulation costs half) and goes through frank-carma's 2x
 * low-pass FIR to 44.1 kHz, which keeps the 22 kHz images out of the DACs
 * with no filter of their own; at 44100 Hz it goes to the ring as it is.
 *
 * The mixer and the engines share their state under ScummVM's mutexes
 * (OSystem::createMutex: pico recursive mutexes, which work across cores).
 */

#include <arm_acle.h>
#include <stdio.h>
#include <string.h>

#include "fq_platform.h"
#include "frank/audio.h"
#include "frank/platform.h"
#include "hardware/sync.h"
#include "hardware/timer.h"
#include "pico.h"

#define OUT_RATE 44100
#define MIX_BLOCK 128

static fq_mix_fn volatile mixer;
static void *volatile mixer_ctx;
static volatile bool in_mixer;
static volatile bool started;
static volatile bool held;          /* the menus are open */
static int mix_rate = 22050;
static volatile uint32_t tone_frames;
static uint32_t tone_phase;
static uint32_t busy_us, busy_t0;
static volatile uint32_t busy_pct;

/* the 2x FIR: phases 0 and 2 of a 4x, 20 taps each (frank-carma's) */
#define TAPS 20
static const int16_t fir[2][TAPS] __attribute__((aligned(4))) = {
    {35, -101, 212, -365, 531, -651, 615, -198, -1423, 29912, 6316, -3509, 2337, -1552, 972, -556, 280, -119, 38, -6},
    {0, 11, -62, 193, -464, 955, -1779, 3170, -5906, 15918, 24686, -5579, 2339, -998, 349, -51, -56, 67, -43, 17},
};
static int16_t hist[2][2 * TAPS];
static uint32_t hist_pos;

static inline uint32_t ld2(const int16_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

static inline int16_t __not_in_flash_func(sat16)(int32_t v) {
    return v > 32767 ? 32767 : v < -32768 ? -32768 : (int16_t)v;
}

static void __not_in_flash_func(upsample)(const int16_t *in, uint32_t *out) {
    uint32_t h = hist_pos;
    for (int i = 0; i < MIX_BLOCK; i++) {
        h = h + 1 == TAPS ? 0 : h + 1;
        hist[0][h] = hist[0][h + TAPS] = in[2 * i];
        hist[1][h] = hist[1][h + TAPS] = in[2 * i + 1];
        const int16_t *wl = &hist[0][h + 1], *wr = &hist[1][h + 1];
        for (int ph = 0; ph < 2; ph++) {
            const int16_t *c = fir[ph];
            int32_t l = 1 << 14, r = 1 << 14;
            for (int k = 0; k < TAPS; k += 2) {
                const uint32_t cc = ld2(c + k);
                l = (int32_t)__smlad(cc, ld2(wl + k), (uint32_t)l);
                r = (int32_t)__smlad(cc, ld2(wr + k), (uint32_t)r);
            }
            out[2 * i + ph] = (uint16_t)sat16(l >> 15) | (uint32_t)(uint16_t)sat16(r >> 15) << 16;
        }
    }
    hist_pos = h;
}

static void __not_in_flash_func(fill_block)(int16_t *block) {
    if (tone_frames) {
        /* a triangle wave, 1 kHz, -12 dBFS */
        for (int i = 0; i < MIX_BLOCK; i++) {
            tone_phase += (uint32_t)(1000ull * 65536 * 65536 / (unsigned)mix_rate);
            int32_t t = (int32_t)(tone_phase >> 16);
            int v = (t < 32768 ? t : 65535 - t) / 2 - 8192;
            block[2 * i] = block[2 * i + 1] = (int16_t)v;
        }
        tone_frames = tone_frames > MIX_BLOCK ? tone_frames - MIX_BLOCK : 0;
        return;
    }
    in_mixer = true;
    __dmb();
    fq_mix_fn fn = held ? NULL : mixer;
    if (fn) {
        fn(mixer_ctx, block, MIX_BLOCK);
    } else {
        memset(block, 0, MIX_BLOCK * 4);
    }
    __dmb();
    in_mixer = false;
}

/* core 1, its loop between the video interrupts: the ring kept full */
void __not_in_flash_func(fq_sound_core1)(void) {
    static int16_t block[MIX_BLOCK * 2];
    static uint32_t out[MIX_BLOCK * 2];
    if (!started) return;
    static uint32_t last_check;
    const uint32_t now = time_us_32();
    if (now - last_check < 1000) return;
    last_check = now;
    const unsigned need = mix_rate == OUT_RATE ? MIX_BLOCK : 2 * MIX_BLOCK;
    while (frank_audio_free() >= need) {
        const uint32_t t0 = time_us_32();
        fill_block(block);
        if (mix_rate == OUT_RATE) {
            for (int i = 0; i < MIX_BLOCK; i++)
                out[i] = (uint16_t)block[2 * i] | (uint32_t)(uint16_t)block[2 * i + 1] << 16;
        } else {
            upsample(block, out);
        }
        frank_audio_write(out, need);
        busy_us += time_us_32() - t0;
    }
    if (now - busy_t0 >= 1000000) {
        busy_pct = busy_us / ((now - busy_t0) / 100);
        busy_us = 0;
        busy_t0 = now;
    }
}

static frank_audio_out_t to_frank(int a) {
    switch (a) {
    case FQ_AUDIO_HDMI: return FRANK_AUDIO_HDMI;
    case FQ_AUDIO_I2S: return FRANK_AUDIO_I2S;
    case FQ_AUDIO_PWM: return FRANK_AUDIO_PWM;
    case FQ_AUDIO_SPEAKER: return FRANK_AUDIO_SPEAKER;
    case FQ_AUDIO_HEADPHONES: return FRANK_AUDIO_HEADPHONES;
    case FQ_AUDIO_HAT: return FRANK_AUDIO_HAT;
    default: return FRANK_AUDIO_AUTO;
    }
}

/* core 0 (the I2S interrupt goes to the calling core: never the video's).
 * The output is the settings'; "auto" is HDMI with an HDMI picture (the
 * TV's speakers), else the board's DAC or PWM. */
void fq_sound_init(void) {
    mix_rate = fq_cfg.mix_rate == OUT_RATE ? OUT_RATE : 22050;
    frank_audio_out_t want = to_frank(fq_cfg.audio);
#if FQ_AUDIO_DEFAULT_HDMI
    if (fq_cfg.audio == FQ_AUDIO_AUTO && frank_audio_available(FRANK_AUDIO_HDMI)) want = FRANK_AUDIO_HDMI;
#endif
    if (!frank_audio_available(want)) want = FRANK_AUDIO_AUTO;
    if (frank_audio_init(want, OUT_RATE) < 0 && frank_audio_init(FRANK_AUDIO_AUTO, OUT_RATE) < 0) {
        printf("sound: no output\n");
        return;
    }
    frank_audio_set_volume(fq_cfg.volume >= 16 ? 0 : (unsigned)(16 - fq_cfg.volume) / 2);
    printf("sound: %s, %d Hz (the mix %d Hz)\n", frank_audio_name(), OUT_RATE, mix_rate);
    memset(hist, 0, sizeof(hist));
    __dmb();
    started = true;
}

int fq_sound_rate(void) { return mix_rate; }

void fq_sound_set_mixer(fq_mix_fn fn, void *ctx) {
    mixer = NULL;
    __dmb();
    /* core 1 may be inside the old one: wait it out */
    const uint32_t t0 = time_us_32();
    while (in_mixer && time_us_32() - t0 < 200000) tight_loop_contents();
    mixer_ctx = ctx;
    __dmb();
    mixer = fn;
}

void fq_sound_hold(bool on) {
    held = on;
    __dmb();
    const uint32_t t0 = time_us_32();
    while (on && in_mixer && time_us_32() - t0 < 200000) tight_loop_contents();
}

void fq_sound_tone(int seconds) { tone_frames = (uint32_t)seconds * (uint32_t)mix_rate; }

const char *fq_sound_output(void) { return frank_audio_name(); }

uint32_t fq_sound_busy_pct(void) { return busy_pct; }

/* the settings' output, at once (core 0: the I2S interrupt goes to the
 * calling core) */
int fq_sound_switch(int out) {
    frank_audio_out_t want = to_frank(out);
#if FQ_AUDIO_DEFAULT_HDMI
    if (out == FQ_AUDIO_AUTO && frank_audio_available(FRANK_AUDIO_HDMI)) want = FRANK_AUDIO_HDMI;
#endif
    if (!frank_audio_available(want)) want = FRANK_AUDIO_AUTO;
    const int r = frank_audio_switch(want, OUT_RATE);
    frank_audio_set_volume(fq_cfg.volume >= 16 ? 0 : (unsigned)(16 - fq_cfg.volume) / 2);
    printf("sound: %s\n", frank_audio_name());
    return r;
}
