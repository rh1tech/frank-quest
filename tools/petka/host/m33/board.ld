/* mps2-an505 (Cortex-M33) laid out as an M2's memory: what the game may have is the same */
ENTRY(m33_reset)
MEMORY {
  CODE (rx)   : ORIGIN = 0x10000000, LENGTH = 4M
  RAM (rw)    : ORIGIN = 0x38000000, LENGTH = 4M
  PSRAM (rw)  : ORIGIN = 0x80000000, LENGTH = 8M
  EXTRA (rw)  : ORIGIN = 0x80800000, LENGTH = 8M   /* the harness's own */
}
SECTIONS {
  .text : { KEEP(*(.vectors)) *(.text .text.*) *(.rodata .rodata.*) *(.init) *(.fini) . = ALIGN(4);
    __preinit_array_start = .; KEEP(*(.preinit_array*)) __preinit_array_end = .;
    __init_array_start = .; KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array)) __init_array_end = .;
    __fini_array_start = .; __fini_array_end = .; } > CODE
  .ARM.extab : { *(.ARM.extab*) } > CODE
  .ARM.exidx : { __exidx_start = .; *(.ARM.exidx*) __exidx_end = .; } > CODE
  .data : ALIGN(8) { *(.data .data.*) } > RAM
  .bss (NOLOAD) : ALIGN(8) { __bss_start__ = .; *(.bss .bss.* COMMON) . = ALIGN(8); __bss_end__ = .; } > RAM
  end = .;
  __HeapLimit = end + (0x20078000 - 0x20071e60);    /* the SRAM heap of an M2 image: 24 KB */
  __StackLimit = ALIGN(__HeapLimit, 4096);
  __StackTop = __StackLimit + 0x7f00;
  __psram_heap_start__ = 0x80020000;                /* as in its map */
  .extra (NOLOAD) : { *(.extra) } > EXTRA
}
