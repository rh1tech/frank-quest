/*
 * FRANK Quest — the night scene (see scene.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "scene.h"

#include <math.h>
#include <stdbool.h>

#include "palette.h"

/* the colours */
enum {
    S_SKY = 0, N_SKY = 26,
    S_STAR = 26, N_STAR = 4,
    S_MOON = 30, N_MOON = 5,
    S_SEA = 35, N_SEA = 8,
    S_GLIT = 43, N_GLIT = 6,
    S_FAR = 49, N_FAR = 3,
    S_ROCK = 52, N_ROCK = 6,
    S_NEAR = 58, N_NEAR = 3,
    S_LIGHT = 61, N_LIGHT = 2,
};

#define SEA_Y 356
#define MOON_X 578
#define MOON_Y 74
#define MOON_R 31
#define FIRE_X 26

static uint32_t hash2(int x, int y) {
    uint32_t h = (uint32_t)x * 0x8DA6B343u ^ (uint32_t)y * 0xD8163841u;
    h ^= h >> 13;
    h *= 0x85EBCA6Bu;
    return h ^ (h >> 16);
}
static int lim(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

/* smooth noise, 0..255, a cell cw x ch pixels */
static int noise(int x, int y, int cw, int ch) {
    const int cx = x / cw, cy = y / ch;
    int fx = (x % cw) * 256 / cw, fy = (y % ch) * 256 / ch;
    fx = fx * fx * (768 - 2 * fx) >> 16;
    fy = fy * fy * (768 - 2 * fy) >> 16;
    const int a = (int)(hash2(cx, cy) & 255), b = (int)(hash2(cx + 1, cy) & 255);
    const int c = (int)(hash2(cx, cy + 1) & 255), d = (int)(hash2(cx + 1, cy + 1) & 255);
    const int t = a * (256 - fx) + b * fx, u = c * (256 - fx) + d * fx;
    return (t * (256 - fy) + u * fy) >> 16;
}

/* ---- the island over the water: a peak and lower hills ---- */

static int island_top(int x) {
    if (x < 356 || x > 640) return 999;
    const float a = (x - 498) / 62.0f, b = (x - 420) / 52.0f, c = (x - 596) / 60.0f;
    float h = 74 * expf(-a * a) + 30 * expf(-b * b) + 38 * expf(-c * c);
    if (x > 486 && x < 510) h -= 7 - fabsf(x - 498.0f) * 0.55f;   /* the crater */
    h += (noise(x, 7, 9, 9) - 128) / 40.0f;
    const float shore = (x - 356) / 24.0f;
    if (shore < 1) h *= shore;
    return SEA_Y - (int)h;
}

/* ---- the headland on the left, nearer than the island: the same slopes,
 * darker, a fire at its lookout and a few huts at its foot ---- */

static int head_top(int x) {
    if (x > 250) return 999;
    const float a = (x + 10) / 96.0f, b = (x - 92) / 44.0f, c = (x - 168) / 46.0f;
    float h = 128 * expf(-a * a) + 50 * expf(-b * b) + 26 * expf(-c * c);
    h += (noise(x, 11, 26, 9) - 128) / 14.0f + (noise(x, 13, 8, 9) - 128) / 34.0f;
    const float shore = (250 - x) / 46.0f;
    if (shore < 1) h *= shore * (2 - shore);
    return SEA_Y + 8 - (int)h;
}

/* ---- the palms, near and black ---- */

static bool palm(int x, int y, int bx, int by, int lean, int h) {
    if (y <= by && y > by - h) {
        const int t = by - y, cx = bx + lean * t * t / (h * h), w = 3 - t * 2 / h + (t % 7 == 0);
        if (x >= cx - w && x <= cx + w) return true;
    }
    const int tx = x - (bx + lean), ty = y - (by - h);
    if (tx < -46 || tx > 46 || ty < -30 || ty > 46) return false;
    if (tx * tx + (ty - 3) * (ty - 3) < 22) return true;   /* the nuts */
    static const struct { int8_t dx, up, fall; } frond[] = {{-42, 14, 34}, {-34, 24, 18}, {-14, 28, 8}, {16, 27, 8},
                                                            {36, 22, 20}, {42, 12, 36}, {-24, 2, 38}, {25, 0, 40}};
    for (int f = 0; f < 8; f++) {
        const int d = frond[f].dx, at = tx * 64 / d;       /* 0..64 along the frond */
        if (at < 0 || at > 64) continue;
        const int cy = -frond[f].up * at * (128 - at) / 4096 + frond[f].fall * at * at / 4096;
        const int hang = 2 + (at > 6 && at < 60 ? ((tx & 3) != 0) * (9 - at / 9) : 0);
        if (ty >= cy - 1 && ty <= cy + hang) return true;
    }
    return false;
}

static int pixel(int x, int y) {
    const int by = bayer[y & 3][x & 3];
    /* near: the beach with its palms */
    if (x > 460) {
        const int beach = 470 - (x - 460) * (x - 460) / 900 + (noise(x, 1, 23, 9) - 128) / 50;
        if (palm(x, y, 604, beach + 6, -34, 112) || palm(x, y, 566, 470, 18, 78) || palm(x, y, 628, 460, 14, 150))
            return S_NEAR + (hash2(x, y) % 9 == 0);
        if (y >= beach) return S_NEAR + (y - beach < 2 ? 2 : 0);
    }
    /* the headland */
    if (x < 250) {
        const int top = head_top(x), foot = SEA_Y + 9 + (noise(x, 17, 21, 9) - 128) / 40;
        const int fx = x - FIRE_X, fy = y - head_top(FIRE_X);
        if (fy <= 0 && fy > -7 && fx >= -2 && fx <= 2 && (fx < 0 ? -fx : fx) * 3 <= 7 + fy) return S_LIGHT + (fy < -3);
        if (y >= top && y < foot) {
            if (y > foot - 15 && y < foot - 4 && x > 96 && x < 214 && hash2(x / 2, y / 3) % 43 == 0) return S_LIGHT + 1;
            if (y - top < 2) return S_ROCK + 3;
            /* the folds run down the slope; the moon is to the right */
            const int n = noise(x - (y - top) * 2 / 3 + 400, y, 24, 40) + noise(x - (y - top) + 400, y, 9, 21) / 2;
            const int t = (n - 176) / 3 + (fx * fx + fy * fy < 900 ? (900 - fx * fx - fy * fy) / 60 : 0);
            return S_ROCK + lim((t + by) >> 4, 0, 2);
        }
    }
    if (y >= SEA_Y) {
        const int d = y - SEA_Y;
        /* the moon's path, wider towards us, in short waves */
        const int half = 10 + d * 2 / 3, off = x - (MOON_X - d * 3 / 2);
        const int run = 3 + d / 9;
        if (off > -half && off < half && y % (1 + d / 40) == 0) {
            const uint32_t h = hash2((x + (int)(hash2(y, 3) % 16)) / run, y);
            if ((int)(h % 100) < 62 - (off < 0 ? -off : off) * 58 / half) return S_GLIT + (int)(h >> 9) % N_GLIT;
        }
        if (hash2(x / (run + 3), y) % 37 == 0) return S_SEA + lim(N_SEA - 1 - d / 20, 2, N_SEA - 1);
        /* the huts' lights in the water */
        if (x > 100 && x < 214 && d > 11 && d < 30 && hash2(x / 5, y) % 41 == 0) return S_LIGHT + 1;
        return S_SEA + lim(((N_SEA - 2) * 16 - d * 16 * (N_SEA - 2) / 124 + by) >> 4, 0, N_SEA - 1);
    }
    /* the island and its village */
    const int it = island_top(x);
    if (y >= it) {
        if (y > SEA_Y - 9 && y < SEA_Y - 2 && x > 392 && x < 470 && hash2(x / 2, y / 2) % 17 == 0) return S_LIGHT + 1;
        return S_FAR + (y - it < 2 ? 2 : (noise(x - y, y, 15, 12) + by * 4 > 170));
    }
    /* the moon */
    const int mx = x - MOON_X, my = y - MOON_Y, md = mx * mx + my * my;
    if (md <= MOON_R * MOON_R) {
        static const int8_t crater[][3] = {{-10, 8, 7}, {11, -9, 5}, {6, 14, 5}, {-12, -12, 4}, {15, 6, 3}, {-1, -3, 4}};
        int t = 4 * 16 - md * 30 / (MOON_R * MOON_R) + (mx - my) / 4;
        for (int i = 0; i < 6; i++) {
            const int cx = mx - crater[i][0], cy = my - crater[i][1], r = crater[i][2], d = cx * cx + cy * cy;
            if (d <= r * r) t -= 20 - (cx + cy > 0 ? 10 : 0);
        }
        return S_MOON + lim((t + by) >> 4, 0, N_MOON - 1);
    }
    /* the sky: the colours down to the horizon, the clouds and the moon's
     * glow lighter in the same ones */
    const float f = (float)y / SEA_Y;
    int t = (int)(powf(f, 1.55f) * (N_SKY - 1) * 16);
    const int cloud = (noise(x + 900, y * 3 + x / 4, 170, 90) * 3 + noise(x, y * 4, 60, 48) * 2 + noise(x, y * 5, 22, 26)) / 6;
    if (cloud > 138) t += lim((cloud - 138) * 3 / 2, 0, 56) * (y > 40 ? 1 : 0) * (400 - y) / 400;
    const int glow = MOON_R * 5;
    if (md < glow * glow) t += (int)((glow - sqrtf((float)md)) * 0.62f);
    /* the stars: single, and a few with rays */
    if (cloud < 150 && y < 270 && md > 4000) {
        const uint32_t h = hash2(x, y);
        if (h % 700 == 0) return S_STAR + (int)(h >> 11) % N_STAR;
        const int gx = x / 64, gy = y / 54;
        const uint32_t g = hash2(gx + 40, gy + 90);
        if (g % 3 == 0) {
            const int dx = x - gx * 64 - 8 - (int)(g >> 5) % 48, dy = y - gy * 54 - 8 - (int)(g >> 12) % 38;
            const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            if ((!ax && ay < 3) || (!ay && ax < 3)) return S_STAR + (int)(g >> 20) % N_STAR;
        }
    }
    return S_SKY + lim((t + by) >> 4, 0, N_SKY - 1);
}

void scene_draw(uint8_t *dst, int w, int h, int y0, int div, uint8_t base) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) *dst++ = (uint8_t)(base + pixel(x * div, (y0 + y) * div));
}

static void ramp(uint32_t *out, int n, const uint32_t *stops, int nstops) {
    for (int i = 0; i < n; i++) {
        const int pos = i * (nstops - 1) * 256 / (n - 1), k = pos >> 8, f = pos & 255;
        out[i] = pal_mix(stops[k], stops[k + 1 < nstops ? k + 1 : k], f);
    }
}

void scene_colors(uint32_t *rgb, unsigned frame) {
    static const uint32_t sky[] = {0x05061C, 0x0C0C38, 0x1E1660, 0x43287E, 0x7C3C8C, 0xBC5484, 0xEE8A78, 0xFFC08C};
    static const uint32_t moon[] = {0xA8A8C8, 0xD4D0D8, 0xF4ECD4, 0xFFFAEC};
    static const uint32_t sea[] = {0x070820, 0x14123E, 0x342460, 0x6A3C78, 0x9C5480};
    static const uint32_t far_[] = {0x1A143C, 0x30225A, 0x64407E};
    static const uint32_t rock[] = {0x0C0A24, 0x15113A, 0x231A4E, 0x4A3472, 0x64407E};
    static const uint32_t near_[] = {0x030308, 0x0C0A1A, 0x34285A};
    ramp(rgb + S_SKY, N_SKY, sky, 8);
    ramp(rgb + S_MOON, N_MOON, moon, 4);
    ramp(rgb + S_SEA, N_SEA, sea, 5);
    ramp(rgb + S_FAR, N_FAR, far_, 3);
    ramp(rgb + S_ROCK, N_ROCK, rock, 5);
    ramp(rgb + S_NEAR, N_NEAR, near_, 3);
    for (unsigned g = 0; g < N_STAR; g++) {        /* four groups, each at its own pace */
        const int t = (int)((frame + g * 47) % (130 + g * 18)), half = (130 + (int)g * 18) / 2;
        rgb[S_STAR + g] = pal_mix(0x4C4888, 0xFFFFFF, (t < half ? t : 2 * half - t) * 256 / half);
    }
    static const uint32_t glit[N_GLIT] = {0x5A4480, 0x8A6494, 0xC898A4, 0xFFF0D0, 0xE8C0B0, 0x9C709C};
    const unsigned at = frame / 7, k = (frame % 7) * 256 / 7;
    for (unsigned i = 0; i < N_GLIT; i++) rgb[S_GLIT + i] = pal_mix(glit[(i + at) % N_GLIT], glit[(i + at + 1) % N_GLIT], (int)k);
    const unsigned fl = hash2((int)(frame / 5), 77) % 64;
    rgb[S_LIGHT] = pal_mix(0xFFB040, 0xFFE090, (int)fl * 4);
    rgb[S_LIGHT + 1] = pal_mix(0xE07828, 0xFFB850, (int)(hash2((int)(frame / 9), 5) % 64) * 4);
}
