/*
 * FRANK Quest - an RP2350 board's stand-in for tests: a Cortex-M33 in QEMU
 * (mps2-an505) with the board's heap, stack, file system and card
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ff.h"
#include "diskio.h"
#include "frank_quest_fs.h"
#include "fq_platform.h"
#include "hardware/structs/watchdog.h"
#include "m33.h"

watchdog_hw_t m33_watchdog;
extern uint32_t __StackLimit[], __StackTop[], __bss_start__[], __bss_end__[];
extern void __libc_init_array(void);
extern void initialise_monitor_handles(void);
extern int main(int, char **);
extern void frank_heap_init(size_t);
void _init(void) {}
void _fini(void) {}
void fq_game_error(const char *m) { printf("BOARD: error(): %s\n", m); m33_exit(98); }
void *__dso_handle;
int __cxa_atexit(void (*f)(void *), void *a, void *d) { return 0; }

static int sh(int op, const void *arg) {
	register int r0 __asm("r0") = op; register const void *r1 __asm("r1") = arg;
	__asm volatile("bkpt 0xab" : "+r"(r0) : "r"(r1) : "memory", "cc");
	return r0;
}
/* does it catch them? 1: LDRD, 2: LDM, 3: VLDR off a word's edge, 4: over the stack's end, 5: a null pointer's write, 6: its read */
static int deeper(int n) { volatile char b[1024]; b[n & 1023] = n; return n ? deeper(n - 1) + b[(n * 7) & 1023] : 0; }
void m33_break(int what) {
	static uint32_t w[8]; uint32_t a = (uint32_t)w + 1;
	if (what == 1) __asm volatile("ldrd r2, r3, [%0]" : : "r"(a) : "r2", "r3");
	if (what == 2) __asm volatile("ldmia %0, {r2, r3}" : : "r"(a) : "r2", "r3");
	if (what == 3) __asm volatile("vldr s0, [%0]" : : "r"(a) : "s0");
	if (what == 4) printf("%d\n", deeper(100));
	if (what == 5) *(volatile uint32_t *)0 = 1;
	if (what == 6) (void)*(volatile uint32_t *)12;
	printf("BOARD: %d was not caught\n", what);
}
void m33_exit(int code) { fflush(stdout); uint32_t a[2] = {0x20026, (uint32_t)code}; for (;;) sh(0x20, a); }
void _exit(int c) { m33_exit(c); }
static void say(const char *s) { sh(4, s); }

/* ---- the stacks, painted ---- */
#define PAINT 0x5a5a5a5au
static uint32_t s_other[256 * 1024 / 4] __attribute__((section(".extra"), aligned(8)));
unsigned m33_stack_used(void) { uint32_t *p = __StackLimit; while (*p == PAINT) p++; return (char *)__StackTop - (char *)p; }
unsigned m33_other_used(void) { uint32_t *p = s_other; uint32_t *e = s_other + sizeof(s_other) / 4; while (p < e && *p == PAINT) p++; return (char *)e - (char *)p; }

/* ---- the player beside the engine: two stacks, one at a time ---- */
static uint32_t s_sp[2]; static int s_on; static void (*s_fn)(void *); static void *s_arg;
__attribute__((naked)) static void swap(uint32_t *save, uint32_t load) {
	__asm volatile("push {r4-r11,lr}\n vpush {s16-s31}\n str sp,[r0]\n mov sp,r1\n vpop {s16-s31}\n pop {r4-r11,pc}\n");
}
static void other(void) { s_fn(s_arg); m33_other(false); for (;;) ; }
void m33_other_start(void (*fn)(void *), void *arg) {
	for (unsigned i = 0; i < sizeof(s_other) / 4; i++) s_other[i] = PAINT;
	uint32_t *p = s_other + sizeof(s_other) / 4 - 2;
	*--p = (uint32_t)other | 1;
	p -= 8 + 16;
	s_sp[1] = (uint32_t)p; s_fn = fn; s_arg = arg;
}
void m33_other(bool on) {
	if (on == s_on) return;
	const int was = s_on; s_on = on;
	__asm volatile("msr msplim, %0" : : "r"(0));
	swap(&s_sp[was], s_sp[on]);
	__asm volatile("msr msplim, %0" : : "r"(s_on ? (uint32_t)s_other : (uint32_t)__StackLimit));
}

/* ---- the time: instructions (QEMU's -icount), and the card's ---- */
#define SYST ((volatile uint32_t *)0xE000E010)
static uint32_t s_last; static uint64_t s_ticks;
static m33_disk_t D;
uint64_t m33_ticks(void) {          /* 20 MHz of QEMU's time */
	const uint32_t n = SYST[2]; s_ticks += (s_last - n) & 0xFFFFFF; s_last = n; return s_ticks;
}
m33_disk_t *m33_disk(void) { return &D; }

/* ---- the card: an image, what is written kept beside it ---- */
static int s_img; static uint32_t s_sectors;
#define OVER 6144
static uint32_t s_at[OVER] __attribute__((section(".extra"))); static unsigned s_nover;
static uint8_t s_over[OVER][512] __attribute__((section(".extra")));
DSTATUS disk_initialize(BYTE d) { return 0; }
DSTATUS disk_status(BYTE d) { return 0; }
static int find(uint32_t s) { for (unsigned i = 0; i < s_nover; i++) if (s_at[i] == s) return i; return -1; }
DRESULT disk_read(BYTE d, BYTE *b, LBA_t s, UINT n) {
	D.commands++; D.sectors += n; if (n == 1) D.singles++;
	uint32_t a[3] = {s_img, (uint32_t)s * 512};
	if (sh(0x0A, a)) return RES_ERROR;
	uint32_t r[3] = {s_img, (uint32_t)b, n * 512};
	if (sh(6, r)) return RES_ERROR;
	for (unsigned i = 0; i < s_nover; i++) if (s_at[i] >= s && s_at[i] < s + n) memcpy(b + 512 * (s_at[i] - s), s_over[i], 512);
	return RES_OK;
}
DRESULT disk_write(BYTE d, const BYTE *b, LBA_t s, UINT n) {
	D.wcommands++; D.wsectors += n;
	for (UINT i = 0; i < n; i++) {
		int k = find(s + i);
		if (k < 0) { if (s_nover == OVER) { say("BOARD: too much written\n"); return RES_ERROR; } k = s_nover++; s_at[k] = s + i; }
		memcpy(s_over[k], b + 512 * i, 512);
	}
	return RES_OK;
}
DRESULT disk_ioctl(BYTE d, BYTE c, void *p) {
	if (c == GET_SECTOR_COUNT) *(LBA_t *)p = s_sectors;
	if (c == GET_SECTOR_SIZE) *(WORD *)p = 512;
	if (c == GET_BLOCK_SIZE) *(DWORD *)p = 1;
	return RES_OK;
}
DWORD get_fattime(void) { return (DWORD)(46 << 25 | 12 << 21 | 25 << 16); }
void sdcard_led_set_active() {} void sdcard_led_tag() {} void sdcard_led_untag() {}
static FATFS s_fs;
bool m33_card(const char *image) {
	uint32_t a[3] = {(uint32_t)image, 1, strlen(image)};
	s_img = sh(1, a); if (s_img < 0) return false;
	uint32_t l[1] = {s_img}; s_sectors = (uint32_t)sh(0x0C, l) / 512;
	return f_mount(&s_fs, "0:", 1) == FR_OK && cabal_fs_init() == CABAL_FS_OK;
}

/* ---- the start, the faults ---- */
static char s_cmd[1024]; static char *s_argv[16];
void m33_start(void) {
	extern uint32_t vectors[];
	*(volatile uint32_t *)0xE000ED08 = (uint32_t)vectors;
	*(volatile uint32_t *)0xE000ED88 |= 0xF << 20;                       /* the FPU */
	*(volatile uint32_t *)0xE000ED24 |= 7 << 16;                         /* the faults apart */
	*(volatile uint32_t *)0xE000ED14 |= 1 << 4;                          /* a division by zero stops, to be seen */
	/* the first 4 KB: no access, so that a null pointer stops here (on the board it reads the boot ROM, and nobody notices) */
	*(volatile uint32_t *)0xE000EDC0 = 0x77;                             /* MAIR0: plain memory */
	*(volatile uint32_t *)0xE000ED98 = 0;
	*(volatile uint32_t *)0xE000ED9C = 0x1000 | 1 << 1;                  /* from there on: all */
	*(volatile uint32_t *)0xE000EDA0 = 0xFFFFFFE0 | 1;
	*(volatile uint32_t *)0xE000ED94 = 1;
	__asm volatile("dsb\n isb");
	for (uint32_t *p = __bss_start__; p < __bss_end__; p++) *p = 0;
	uint32_t *sp; __asm volatile("mov %0, sp" : "=r"(sp));
	for (uint32_t *p = __StackLimit; p < sp - 16; p++) *p = PAINT;
	__asm volatile("msr msplim, %0" : : "r"(__StackLimit));                /* over its end: a fault */
	SYST[1] = 0xFFFFFF; SYST[2] = 0; SYST[0] = 5;
	initialise_monitor_handles();
	frank_heap_init(8 * 1024 * 1024);
	__libc_init_array();
	uint32_t a[2] = {(uint32_t)s_cmd, sizeof s_cmd}; sh(0x15, a);
	int n = 0; for (char *t = strtok(s_cmd, " "); t && n < 15; t = strtok(0, " ")) s_argv[n++] = t;
	m33_exit(main(n, s_argv));
}
void m33_fault(uint32_t *f, uint32_t *regs) {
	char b[400];
	__asm volatile("msr msplim, %0" : : "r"(0));
	snprintf(b, sizeof b, "\nBOARD: FAULT cfsr %08lx mmfar %08lx bfar %08lx pc %08lx lr %08lx r0 %08lx r1 %08lx r2 %08lx r3 %08lx sp %p %s\n",
		*(volatile uint32_t *)0xE000ED28, *(volatile uint32_t *)0xE000ED34, *(volatile uint32_t *)0xE000ED38, f[6], f[5], f[0], f[1], f[2], f[3], (void *)f, s_on ? "(the player's)" : "");
	say(b); m33_exit(99);
}
__attribute__((naked)) void m33_fault_entry(void) { __asm volatile("mrs r0, msp\n push {r4-r11}\n mov r1, sp\n ldr r2, =m33_fault_stack\n mov r3, #0\n msr msplim, r3\n b m33_fault\n"); }
uint32_t m33_fault_stack[1];
__attribute__((naked)) void m33_reset(void) { __asm volatile("ldr r0, =__StackTop\n mov sp, r0\n b m33_start\n"); }
__attribute__((section(".vectors"), used)) uint32_t vectors[16] = {
	(uint32_t)__StackTop, (uint32_t)m33_reset, (uint32_t)m33_fault_entry, (uint32_t)m33_fault_entry, (uint32_t)m33_fault_entry,
	(uint32_t)m33_fault_entry, (uint32_t)m33_fault_entry, (uint32_t)m33_fault_entry};
