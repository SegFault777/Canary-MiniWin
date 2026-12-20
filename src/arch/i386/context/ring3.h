/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_RING3_H
#define MW_RING3_H
#include "apps/progwin.h"
#include "arch/i386/mm/paging.h"
#include "kernel/types.h"
#include "ui/window.h"

/* ring3.h -- programs that run in RING 3 (1.1-alpha-14).
 *
 * A program built with `tools/build_mwp.sh --ring3` (MWP_FLAG_RING3 in its trailer, "ABI 3": sdk/include/mwp_abi.h) does not call the kernel's
 * functions: it runs with the CPU in privilege level 3, in pages the kernel marked as the program's (paging.h: the user bit), and asks for
 * everything with `int 0x80` -- eax = a MW_SYS_* number, ebx ecx edx esi edi = the arguments, the answer comes back in eax. What that buys:
 *   - it cannot read or write a kernel page, another window's memory, the page tables or a device: that is a PAGE FAULT, and (as for any program
 *     in a window: apps/progwin.h) only the program is stopped, with a sentence on the status line;
 *   - it cannot execute cli/sti/in/out/lgdt/mov cr3 ...: that is a GENERAL PROTECTION FAULT;
 *   - every pointer it hands the kernel is checked against the pages it owns BEFORE the kernel touches it (pg_user_ok(), r3_str()).
 *
 * HOW IT FITS THE WINDOW. The program is still a coroutine on apps/progwin.h's stack, resumed once per desktop frame: pw_trampoline() calls
 * r3_run(), which `iret`s into ring 3 and never comes back through that frame. From then on the program lives in ring 3 and the same stack
 * (pw.stack) is its KERNEL stack: the TSS (paging.h) names the top of it as esp0, so `int 0x80` and every exception land there. A
 * syscall that waits (present, key_poll, sleep_ms, menu_popup) calls pw_yield() -- the coroutine switch -- from inside the handler exactly as
 * a ring-0 program does, and the handler resumes later and `iret`s back to the program. EXIT, or a fault, switches to the desktop's stack for
 * good, as before. Interrupts stay OFF (IF = 0, and a ring-3 program cannot turn them on: the kernel has no interrupt-driven code to protect).
 *
 * WHAT THE PROGRAM OWNS -- in an ADDRESS SPACE OF ITS OWN (paging.h as_t): (1) the loader's slot, 0x8F1000 .. 0x900000, as pages that are its alone
 * (the file is copied there; the rest is zero, a place for globals) -- the same virtual addresses in every program, different physical pages, which is
 * why several programs can run at once; (2) a 64 KB stack with an unmapped guard page under it; (3) heap blocks from MW_SYS_MEM_ALLOC: whole pages
 * plus a guard page, the object right-aligned against it (r3_alloc), at most 64 blocks and 4 MB. Everything else -- the kernel, the other programs --
 * is simply not mapped for it. When the program ends its pages go back and its directory is destroyed.
 * The page at 0x8F0000 is the kernel's table for ring-0 programs; a native ring-3 program does not see it (its own table of `int 0x80` stubs lives in its
 * data, sdk/include/mw_abi3.h) -- and a program built the classic way gets, at that address, a user-side copy made of stubs (compat_rt, below).
 *
 * LIMITS, plainly: a program's own bugs INSIDE its own memory are its own business -- nothing can stop a program that overwrites its own variables
 * (the guard pages, the stack protector of --ring3 builds and the checked free() catch the common memory errors, not all of them); IA-32 has no
 * no-execute bit without PAE, so its data can be executed by itself, harmlessly to everybody else. Needs: paging.h (as_t), apps/progwin.h (pw, pw_yield),
 * mwp_api2.h (the kernel's implementation of each call), ui/ctxmenu_actions.h (menu_popup). */

#include "compat_rt_blob.h"            /* GENERATED (tools/gen_compat_rt.py, run by build.sh): the classic-program runtime, see compat_rt.c */

#define R3_USTACK_BYTES   (64u * 1024u)
#define R3_KSTACK_RESERVE 4096u            /* the top of pw.stack: the frames of pw_trampoline()/r3_enter(), abandoned by the iret; esp0 sits below them */
#define R3_HEAP_CAP       (4u * 1024u * 1024u)
#define R3_STR_MAX        512u             /* the longest string a call takes (paths, titles, labels) */

/* ---------------------------------------------------------------- the int 0x80 gate */
void mw_isr_80(void);

void r3_init(void);

/* The kernel's own segments (after a fault or an exit left ds/es at the program's 0x33). */
#if defined(MW_X86_64) || defined(MW_AARCH64)
static inline void r3_kernel_segs(void) { }        /* long mode ignores ds/es/fs/gs in the kernel, and reloading them with ring-0 selectors would null them on the way back to the program */
#else
static inline void r3_kernel_segs(void) {
    __asm__ volatile ("movw $0x10, %%ax\n movw %%ax, %%ds\n movw %%ax, %%es\n movw %%ax, %%fs\n movw %%ax, %%gs\n" : : : "eax");
}
#endif

/* ---------------------------------------------------------------- what the program owns */
#define R3_SLOT_BASE MWP_LOAD_ADDR
#define R3_SLOT_END  MW_MWP_END
#define R3_SLOT_PAGES ((R3_SLOT_END - R3_SLOT_BASE) / MM_PAGE)

/* Flushes the TLB of the live address space (a page changed owner or went away while the CPU may still remember it). */
static inline void r3_flush(void) { as_enter(&pw.as); }

/* Called by pw_launch_args() after mwp_load() has put the file in the kernel's loader slot: the program gets an ADDRESS SPACE of its own -- the
 * slot's pages are copied into pages that are its alone and mapped at the same virtual addresses (0x8F1000 ..), the rest of the slot is zero (so
 * globals start at 0), and it gets a 64 KB stack with an unmapped guard page under it. The kernel's slot is free for the next program at once.
 * Returns 0, or a sentence. */
const char *r3_prepare(u32 loaded_bytes);

/* Gives everything of the ring-3 run back (pw_free_run() calls it, under the KERNEL's directory): the program's heap blocks, stack, slot pages, then the
 * address space itself. Nothing of it is reachable from any other program: their directories never had these pages as user pages. */
void r3_release(void);

void r3_run(void);

/* The records MW_SYS_DIR_LIST writes: [u32 size][u32 is_dir][name, NUL, padded to 4 bytes], one after the other. */
typedef struct { u8 *buf; u32 size, used; int count; } r3_ls_t;

/* ---------------------------------------------------------------- the system calls */
#define R3_BAD  (-1)


#endif
