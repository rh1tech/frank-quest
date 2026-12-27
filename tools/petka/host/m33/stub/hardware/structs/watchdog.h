#pragma once
#include <stdint.h>
typedef struct { uint32_t scratch[8]; } watchdog_hw_t;
extern watchdog_hw_t m33_watchdog;
#define watchdog_hw (&m33_watchdog)
