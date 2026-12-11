/*
 * FRANK Quest - keys for the firmware UI (frank-idtech1's fui_input.c): the
 * keyboards, the mouse's buttons and wheel, the pads (as fq_input gives
 * them). The navigation keys repeat here: 400 ms, then 30 a second.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "fq_platform.h"
#include "fui.h"
#include "pico/stdlib.h"

#define REPEAT_DELAY_MS 400
#define REPEAT_RATE_MS 33

static int held = -1;
static uint32_t next_repeat;

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

static bool repeats(int k) {
    return k == FUI_K_UP || k == FUI_K_DOWN || k == FUI_K_LEFT || k == FUI_K_RIGHT || k == FUI_K_PGUP ||
           k == FUI_K_PGDN;
}

/* the pointer moved a long way up or down: one step of the list */
static int mouse_acc;

int fui_key(int timeout_ms) {
    const uint32_t start = now_ms();
    for (;;) {
        fq_event_t ev;
        while (fq_input_next(&ev)) {
            int k = -1;
            switch (ev.type) {
            case FQ_EV_KEYDOWN:
                k = ev.hid == FUI_K_KP_ENTER ? FUI_K_ENTER : ev.hid;
                if (ev.hid >= 0xE0) k = -1;   /* the modifiers alone */
                if (k >= 0) {
                    if (k == held) continue;
                    held = repeats(k) ? k : -1;
                    next_repeat = now_ms() + REPEAT_DELAY_MS;
                    return k;
                }
                break;
            case FQ_EV_KEYUP:
                if (ev.hid == held) held = -1;
                break;
            case FQ_EV_LDOWN: return FUI_K_ENTER;
            case FQ_EV_RDOWN: return FUI_K_ESC;
            case FQ_EV_WHEELUP: return FUI_K_UP;
            case FQ_EV_WHEELDOWN: return FUI_K_DOWN;
            default: break;
            }
        }
        const uint32_t t = now_ms();
        if (held >= 0 && (int32_t)(t - next_repeat) >= 0) {
            next_repeat = t + REPEAT_RATE_MS;
            return held;
        }
        if (timeout_ms >= 0 && (int)(t - start) >= timeout_ms) return -1;
        busy_wait_us_32(200);
    }
    (void)mouse_acc;
}

void fui_key_flush(void) {
    fq_input_flush();
    held = -1;
}
