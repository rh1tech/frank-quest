/*
 * FRANK Quest - the C heap (FRANK_OWN_HEAP), from frank-diablo's dx_malloc.c.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * newlib's allocator entry points (_malloc_r & co) on three dlmalloc
 * mspaces (frank-sdk's dlmalloc):
 *   SRAM     after .bss: what was allocated before the PSRAM came up, and
 *            the drivers' small blocks;
 *   block    the SRAM behind the game's two frame buffers (fq_block):
 *            fq_sram_malloc(), the running game's screen and mutexes. The
 *            menus' screen lies over it: over a paused game it waits in the
 *            PSRAM (fq_block_out), in the launcher it is empty;
 *   persist  the top FQ_PERSIST_KB of the PSRAM: the launcher's and the
 *            drivers' large blocks, everything allocated outside a game;
 *   game     the rest of the PSRAM: every allocation while a game runs
 *            (fq_heap_session(true)). When the game ends the whole space is
 *            made anew (fq_heap_game_reset): whatever an engine forgot to
 *            free goes with it, and the next game starts on a clean heap.
 * free/realloc dispatch on the address. Both cores may allocate (core 1
 * mixes the sound): every entry point holds a hardware spinlock, with
 * interrupts left on (frank-sdk heap.c: a PSRAM allocation walks the lists
 * for tens of microseconds, the video's line interrupt must not wait).
 */

#include <errno.h>
#include <reent.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fq_platform.h"
#include "frank/platform.h"
#include "frank/psram.h"
#include "hardware/structs/watchdog.h"
#include "hardware/sync.h"

typedef void *mspace;
extern mspace create_mspace_with_base(void *base, size_t capacity, int locked);
extern void *mspace_malloc(mspace msp, size_t bytes);
extern void *mspace_memalign(mspace msp, size_t alignment, size_t bytes);
extern void *mspace_realloc(mspace msp, void *ptr, size_t bytes);
extern void mspace_free(mspace msp, void *ptr);
extern size_t mspace_usable_size(const void *ptr);

extern uint8_t end[];          /* end of .bss: the SRAM heap's start */
extern uint8_t __HeapLimit[];  /* end of the RAM region */
extern uint8_t __psram_heap_start__[];

#ifndef FQ_PERSIST_KB
#define FQ_PERSIST_KB 1408   /* the menus: two 640x480 layers, the block aside, pictures */
#endif
/* blocks up to this size go to SRAM outside a game */
#define SRAM_SMALL 1024

typedef struct {
    mspace msp;
    uintptr_t base, top;
    size_t used, peak;
} space_t;

static space_t sram, block, persist, game;
uint8_t fq_block[FQ_BLOCK_BYTES] __attribute__((aligned(8)));
static uint8_t *aside;              /* PSRAM, kept once taken */
static volatile bool block_is_out;  /* the menus have it */
static volatile bool in_game;

#define HEAP_LOCK spin_lock_instance(PICO_SPINLOCK_ID_OS1)
static inline void lock(void) { spin_lock_unsafe_blocking(HEAP_LOCK); }
static inline void unlock(void) { spin_unlock_unsafe(HEAP_LOCK); }

static inline bool in_space(const space_t *s, const void *p) {
    return s->msp && (uintptr_t)p >= s->base && (uintptr_t)p < s->top;
}

static void space_make(space_t *s, uintptr_t base, uintptr_t top) {
    s->base = base;
    s->top = top;
    s->used = 0;
    s->msp = top > base + 4096 ? create_mspace_with_base((void *)base, top - base, 0) : NULL;
}

static void sram_init(void) {
    uintptr_t b = ((uintptr_t)end + 15) & ~(uintptr_t)15;
    space_make(&sram, b, (uintptr_t)__HeapLimit);
}

static void *space_alloc(space_t *s, size_t n, size_t align) {
    if (!s->msp) return NULL;
    void *p = align > 8 ? mspace_memalign(s->msp, align, n) : mspace_malloc(s->msp, n);
    if (p) {
        s->used += mspace_usable_size(p);
        if (s->used > s->peak) s->peak = s->used;
    }
    return p;
}

static space_t *space_of(const void *p) {
    if (in_space(&game, p)) return &game;
    if (in_space(&persist, p)) return &persist;
    if (in_space(&sram, p)) return &sram;
    if (in_space(&block, p)) return &block;
    return NULL;
}

static void *any_alloc(size_t n, size_t align) {
    void *p = NULL;
    if (!sram.msp) sram_init();
    if (in_game) {
        p = space_alloc(&game, n, align);
        if (!p) p = space_alloc(&persist, n, align);
    } else {
        if (n <= SRAM_SMALL || !persist.msp) p = space_alloc(&sram, n, align);
        if (!p) p = space_alloc(&persist, n, align);
    }
    if (!p) p = space_alloc(&sram, n, align);
    return p;
}

static void any_free(void *p) {
    space_t *s = space_of(p);
    if (!s || (s == &block && block_is_out)) return;
    s->used -= mspace_usable_size(p);
    mspace_free(s->msp, p);
}

/* A game that keeps what it could load again (SCUMM's resources) lets go of
 * it here when its memory is full; core 0 only */
static void (*low_fn)(void *);
static void *low_ctx;
void fq_heap_on_low(void (*fn)(void *), void *ctx) {
    low_fn = fn;
    low_ctx = ctx;
}

static bool make_room(void) {
    static bool busy;
    if (!low_fn || busy || get_core_num() != 0) return false;
    busy = true;
    const size_t before = game.used;
    low_fn(low_ctx);
    busy = false;
    printf("heap: full, the game let go of %u KB\n", (unsigned)((before - game.used) / 1024));
    return game.used < before;
}

/* ---- newlib's allocator entry points ---- */

void *_malloc_r(struct _reent *r, size_t n) {
    lock();
    void *p = any_alloc(n, 8);
    unlock();
    if (!p && make_room()) {
        lock();
        p = any_alloc(n, 8);
        unlock();
    }
    if (!p) {
        r->_errno = ENOMEM;
        watchdog_hw->scratch[2] = (uint32_t)n;
        printf("*** out of memory: %u bytes (game %u/%u KB, peak %u KB)\n", (unsigned)n,
               (unsigned)(game.used / 1024), (unsigned)((game.top - game.base) / 1024),
               (unsigned)(game.peak / 1024));
    }
    return p;
}

void _free_r(struct _reent *r, void *p) {
    (void)r;
    if (!p) return;
    lock();
    any_free(p);
    unlock();
}

/* the copy outside the lock (frank-sdk heap.c: a big buffer grown with the
 * other core spinning on the lock) */
void *_realloc_r(struct _reent *r, void *p, size_t n) {
    if (!p) return _malloc_r(r, n);
    if (!n) {
        _free_r(r, p);
        return NULL;
    }
    lock();
    space_t *s = space_of(p);
    const size_t old = mspace_usable_size(p);
    if (n <= old) {
        unlock();
        return p;
    }
    void *q = NULL;
    /* in place in a space a game may use; never move a block between a
     * game's space and the others behind the session's back */
    if (s && (s != &game || in_game)) {
        q = mspace_realloc(s->msp, p, n);
        if (q) {
            s->used += mspace_usable_size(q) - old;
            if (s->used > s->peak) s->peak = s->used;
            unlock();
            return q;
        }
    }
    q = any_alloc(n, 8);
    unlock();
    if (!q) {
        r->_errno = ENOMEM;
        return NULL;
    }
    memcpy(q, p, old);
    _free_r(r, p);
    return q;
}

void *_calloc_r(struct _reent *r, size_t a, size_t b) {
    size_t n = a * b;
    if (b && n / b != a) {
        r->_errno = ENOMEM;
        return NULL;
    }
    void *p = _malloc_r(r, n);
    if (p) memset(p, 0, n);
    return p;
}

void *_memalign_r(struct _reent *r, size_t align, size_t n) {
    lock();
    void *p = any_alloc(n, align);
    unlock();
    if (!p) r->_errno = ENOMEM;
    return p;
}

size_t _malloc_usable_size_r(struct _reent *r, void *p) {
    (void)r;
    return p ? mspace_usable_size(p) : 0;
}

/* ---- the game session ---- */

void fq_heap_session(bool game_running) {
    lock();
    in_game = game_running;
    unlock();
}

/* the block's heap, empty: with the game's session (rp2350-system's screen
 * and mutexes are gone with the OSystem) */
static void block_make(void) {
    space_make(&block, (uintptr_t)fq_block + 2 * FQ_W * FQ_H, (uintptr_t)fq_block + FQ_BLOCK_BYTES);
}

static bool block_big;
void fq_heap_big(bool on) {
    lock();
    block_big = on;
    block.msp = NULL;
    block.used = 0;
    unlock();
}

bool fq_block_out(void) {
    if (block_is_out) return true;
    if (!aside) aside = fq_persist_malloc(FQ_BLOCK_BYTES);
    if (!aside) return false;
    lock();
    memcpy(aside, fq_block, FQ_BLOCK_BYTES);
    block_is_out = true;
    unlock();
    return true;
}

void fq_block_in(void) {
    if (!block_is_out) return;
    lock();
    memcpy(fq_block, aside, FQ_BLOCK_BYTES);
    block_is_out = false;
    unlock();
}

void fq_heap_game_reset(void) {
    lock();
    in_game = false;
    const size_t peak = game.peak;
    space_make(&game, game.base, game.top);
    game.peak = peak;
    block.msp = NULL;   /* made at its next use: the menus draw there until then */
    unlock();
}

void *fq_sram_malloc(size_t n) {
    lock();
    if (!sram.msp) sram_init();
    void *p = NULL;
    if (in_game && !block_is_out && !block_big) {
        if (!block.msp) block_make();
        p = space_alloc(&block, n, 8);
    }
    if (!p) p = space_alloc(&sram, n, 8);
    unlock();
    return p;
}

void *fq_persist_malloc(size_t n) {
    lock();
    void *p = space_alloc(&persist, n, 8);
    unlock();
    return p;
}

size_t fq_heap_game_free(void) {
    return game.top - game.base - game.used;
}

/* ---- frank-sdk's calls into the heap (FRANK_OWN_HEAP) ---- */

/* its constructor, once the PSRAM is up */
void frank_heap_init(size_t psram_bytes) {
    lock();
    if (!sram.msp) sram_init();
    if (psram_bytes && !game.msp) {
        const uintptr_t pb = ((uintptr_t)__psram_heap_start__ + 4095) & ~(uintptr_t)4095;
        const uintptr_t pe = FRANK_PSRAM_BASE + psram_bytes;
        const uintptr_t split = pe - (uintptr_t)FQ_PERSIST_KB * 1024u;
        if (split > pb + 1024 * 1024) {
            space_make(&game, pb, split);
            space_make(&persist, split, pe);
        }
    }
    unlock();
}

void frank_heap_add_psram(size_t bytes) {
    frank_heap_init(bytes);
}

void frank_heap_report(void) {
    printf("heap: SRAM %u/%u KB (peak %u), block %u KB (peak %u), persist %u/%u KB (peak %u), game %u/%u KB (peak %u)%s\n",
           (unsigned)(sram.used / 1024), (unsigned)((sram.top - sram.base) / 1024), (unsigned)(sram.peak / 1024),
           (unsigned)(block.used / 1024), (unsigned)(block.peak / 1024),
           (unsigned)(persist.used / 1024), (unsigned)((persist.top - persist.base) / 1024),
           (unsigned)(persist.peak / 1024), (unsigned)(game.used / 1024),
           (unsigned)((game.top - game.base) / 1024), (unsigned)(game.peak / 1024), in_game ? " (in a game)" : "");
}


/* the drivers' (PWM's buffer, VGA's lines): never the block */
void *frank_sram_malloc(size_t n) {
    lock();
    if (!sram.msp) sram_init();
    void *p = space_alloc(&sram, n, 8);
    unlock();
    return p;
}

void *frank_psram_malloc(size_t n) { return fq_persist_malloc(n); }

size_t frank_sram_free(void) { return sram.top - sram.base - sram.used; }

size_t frank_psram_free(void) { return (persist.top - persist.base - persist.used) + fq_heap_game_free(); }
