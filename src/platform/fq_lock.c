/*
 * FRANK Quest - a recursive lock for both cores that never masks interrupts.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ScummVM's mutexes (OSystem::createMutex) and the SD card's lock: the
 * engine on core 0 and the mixer on core 1 share them. pico's mutexes take
 * a hardware spinlock with interrupts off; with the mutex in PSRAM (where
 * new put it) one access inside that window could wait tens of
 * microseconds behind core 0's QMI traffic (Full Throttle's SMUSH video),
 * and core 1's video line interrupt came late: the HDMI DMA chain broke for
 * good. Here the hardware spinlock (OS2) guards only the owner test, with
 * interrupts on; the lock lives in SRAM; a waiter spins with interrupts on.
 * No interrupt handler takes these locks.
 */

#include "fq_platform.h"
#include "hardware/sync.h"
#include "pico/platform.h"

#define SPIN spin_lock_instance(PICO_SPINLOCK_ID_OS2)

void fq_rlock_init(fq_rlock_t *l) {
    l->owner = -1;
    l->depth = 0;
}

void __not_in_flash_func(fq_rlock_enter)(fq_rlock_t *l) {
    const int32_t me = (int32_t)get_core_num();
    if (l->owner == me) {   /* only this core sets owner to itself */
        l->depth++;
        return;
    }
    for (;;) {
        spin_lock_unsafe_blocking(SPIN);
        if (l->owner < 0) {
            l->owner = me;
            l->depth = 1;
            spin_unlock_unsafe(SPIN);
            __dmb();
            return;
        }
        spin_unlock_unsafe(SPIN);
        for (int i = 0; i < 16; i++) tight_loop_contents();
    }
}

bool __not_in_flash_func(fq_rlock_try)(fq_rlock_t *l) {
    const int32_t me = (int32_t)get_core_num();
    if (l->owner == me) {
        l->depth++;
        return true;
    }
    bool ok = false;
    spin_lock_unsafe_blocking(SPIN);
    if (l->owner < 0) {
        l->owner = me;
        l->depth = 1;
        ok = true;
    }
    spin_unlock_unsafe(SPIN);
    __dmb();
    return ok;
}

void __not_in_flash_func(fq_rlock_exit)(fq_rlock_t *l) {
    if (l->depth && --l->depth == 0) {
        __dmb();
        l->owner = -1;
    }
}
