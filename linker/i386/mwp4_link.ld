/* SPDX-License-Identifier: GPL-3.0-only */
/* Large programs (SDK 4.0, ABI 4, "@mwp large"): loaded at MWP4_BASE in their own address space (sdk/include/mwp_abi.h). The whole 256 KB window is
 * zeroed before the file is copied in, so unlike linker/i386/mwp_link.ld these keep .bss: globals that start at zero work. */
ENTRY(mwp_entry)

SECTIONS
{
    . = 0xA0000000; /* = MWP4_BASE */

    .text : { *(.text.mwp_entry) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss : { *(.bss*) *(COMMON) }
    ASSERT(. <= 0xA0000000 + 0x40000, "the program does not fit in 256 KB (MWP4_SPACE)")

    /DISCARD/ : { *(.eh_frame*) *(.comment*) *(.note*) }
}
