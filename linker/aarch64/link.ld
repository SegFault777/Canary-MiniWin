/* SPDX-License-Identifier: GPL-3.0-only */
/* 1.1-alpha-15-w: the AArch64 kernel on QEMU's virt machine: RAM starts at 0x40000000 (MW_RAM_BASE, src/arch/i386/mm/memmap.h) and the layout of the x86 kernel is placed that far up,
 * so the kernel runs at MW_RAM_BASE + 0x900000 and has 2 MB (to MW_KERNEL_END). The UEFI loader copies the flat binary to the link address. */
OUTPUT_ARCH(aarch64)
ENTRY(_start)

/* Every section pattern below uses the trailing "*" wildcard
 * (.text*, .data*, etc.) instead of matching the bare section name.
 * That's not decoration -- it's load-bearing. Compiling with
 * -ffunction-sections/-fdata-sections (see build.sh) puts every single
 * function and global into its own uniquely-named section (.text.foo,
 * .data.bar, ...) specifically so the linker's --gc-sections pass can
 * throw away the ones nothing calls. Match only the bare ".text" here
 * and every one of those per-function sections silently falls through
 * the cracks -- gc-sections has nothing to collect, and the whole
 * optimization quietly does nothing while looking like it's enabled.
 * This is exactly the kind of "builds fine, works fine, just doesn't
 * do the one thing you added it for" mistake that's invisible until
 * someone diffs the binary size before and after. */
SECTIONS
{
    /* 1.1-alpha-14: the kernel no longer runs from low memory (where code + .bss had to squeeze under 0x9EC00, ~560 KB in all). src/arch/i386/boot/stage2.asm
     * unpacks the LZ4-packed kernel from the disk to this address; src/arch/i386/mm/memmap.h calls it MW_KERNEL_BASE (keep the two in step) and gives it
     * 1 MB (up to MW_KERNEL_END, where the memory manager's heap begins). */
    . = 0x40900000;
    _kernel_start = .;

    .text : {
        *(.text.entry)
        *(.text*)
    }

    .rodata : {
        *(.rodata*)
    }

    /* paging.h makes everything below this address (the kernel's code and constants) READ-ONLY, so a stray write into them is a page
     * fault instead of silent damage. Page granularity: .data must start on a fresh page, hence the alignment. */
    . = ALIGN(4096);
    _ro_end = .;

    /* 1.1-alpha-15-u: everything the web engine (src/web/*) and MiniWeb (src/apps/web/*) keep in static variables -- initialised (.data) and zero (.bss) alike -- is
     * collected here, in one block, so that each MiniWeb window can have a state of its own: apps/web/ctx.c copies this whole block (about 80 KB) and the engine's
     * memory region (memmap.h MW_RD_*) out and in when the active MiniWeb window changes. The zero part is stored in the image as zeros (it packs to nothing) and is
     * NOT cleared by kentry.asm (it lies outside _bss_start.._bss_end), which is why it must start as the image has it: ctx.c keeps a copy of it as the template of a new window.
     * The patterns match the path the linker is given (build/obj/web/css.c.o, build/obj/apps/web/state.c.o): a new file in either directory joins it by itself --
     * so the code that does the swapping (src/apps/webctx.c) lives OUTSIDE them: its own variables must not be swapped. */
    . = ALIGN(16);
    .webstate : {
        _webst_start = .;
        *obj/web/*.o(.data* .bss* COMMON)
        *obj/apps/web/*.o(.data* .bss* COMMON)
        . = ALIGN(16);
        _webst_end = .;
    }

    .data : {
        *(.data*)
    }

    .bss : {
        _bss_start = .;
        *(.bss*)
        *(COMMON)
        _bss_end = .;
    }

    /* Debug/metadata sections nobody at runtime ever reads -- a
     * freestanding kernel with no debugger attached has no use for
     * unwind tables or comment strings, so drop them instead of
     * shipping them inside the boot image. */
    /DISCARD/ : {
        *(.eh_frame*)
        *(.comment*)
        *(.note*)
    }
}
