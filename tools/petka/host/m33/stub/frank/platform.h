/* the emulated board: what fq_heap.c, fq_lock.c and frank_quest_fs.c take from frank-sdk */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
static inline void frank_watchdog_feed(void) {}
