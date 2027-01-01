/* SPDX-License-Identifier: GPL-3.0-only */
/* Shared libraries (.slb, sdk/include/mw_slb.h): linked at 0, relocated by the loader. Nothing is garbage-collected: every global is an export. */
SECTIONS
{
    . = 0;
    .text : { *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) *(.got*) }
    .bss : { *(.bss*) *(COMMON) }
    /DISCARD/ : { *(.eh_frame*) *(.comment*) *(.note*) }
}
