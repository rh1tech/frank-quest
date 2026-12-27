#pragma once
#include <stdint.h>
#define PICO_SPINLOCK_ID_OS1 14
#define PICO_SPINLOCK_ID_OS2 15
#define spin_lock_instance(n) (n)
#define spin_lock_unsafe_blocking(l) ((void)(l))
#define spin_unlock_unsafe(l) ((void)(l))
#define __dmb() __asm volatile("dmb")
static inline unsigned get_core_num(void) { return 0; }
