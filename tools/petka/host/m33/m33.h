/* the emulated board (board.c) */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { uint32_t commands, sectors, singles, wcommands, wsectors; } m33_disk_t;
m33_disk_t *m33_disk(void);
bool m33_card(const char *image);
uint64_t m33_ticks(void);
unsigned m33_stack_used(void);
unsigned m33_other_used(void);
void m33_other_start(void (*fn)(void *), void *arg);
void m33_other(bool on);
void m33_exit(int code);
void m33_break(int what);
void frank_heap_report(void);
#ifdef __cplusplus
}
#endif
