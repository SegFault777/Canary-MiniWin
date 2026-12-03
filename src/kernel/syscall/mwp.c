/* SPDX-License-Identifier: GPL-3.0-only */
/* mwp.c -- the definitions of kernel/syscall/mwp.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "kernel/syscall/mwp.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/console/vga.h"
#include "fs/mwfs/fs.h"
#include "gfx/font/font.h"
#include "gfx/font/font_ko.h"
#include "kernel/syscall/mwp_trailer.h"
#include "kernel/types.h"
#include "sdk/include/mwp_abi.h"

/* Fills in the syscall table. Called once at boot, well before any
 * program could possibly run -- see kernel_main()'s init sequence. */
void mwp_init(void) {
    mwp_syscalls_t *t = (mwp_syscalls_t *)MWP_SYSCALL_TABLE_ADDR;
    t->put_pixel     = bb_putpixel;
    t->fill_rect     = bb_fillrect;
    t->draw_rect     = bb_rect;
    t->draw_string   = font_draw_string;
    t->draw_string_ko = ko_draw_mixed_string;
    t->present       = vga_present;
    t->key_poll      = 0; /* wired up from kernel.c, which owns the
                           * keyboard IRQ buffer this would need to
                           * drain -- mwp.h itself doesn't touch hardware
                           * state directly, same separation as every
                           * other kernel.c <-> *.h relationship in this
                           * codebase */
    t->screen_w      = VGA_WIDTH;
    t->screen_h      = VGA_HEIGHT;
}

mwp_mem_t mwp_mem_legacy;

mwp_mem_t *mwp_mem = &mwp_mem_legacy;

/* Runs right after a program returns (mwp_api2.h frees the memory the program left allocated). */
void (*mwp_on_exit)(void) = 0;

void (*mwp_on_start)(void) = 0;

const char *mwp_load_error = 0;           /* why the last mwp_load() said no, when it is more than "the slot is bad" */

u16 mwp_loaded_flags = 0;                 /* the trailer flags of the program mwp_load() last loaded (MWP_FLAG_RING3 ...) */

u32 mwp_loaded_bytes = 0;                 /* ... and how many bytes of it are in the slot */

/* Copies program `slot` to MWP_LOAD_ADDR and returns its entry function, or 0 if the slot is empty or anything about it looks wrong
 * (see mwp_run's comment: this loader never hands out an entry point into memory it did not fill completely). */
mwp_entry_fn mwp_load(int slot) {
    u32 len = 0, entry_offset = 0;
    if (!prog_check_slot(slot, &len, &entry_offset, 0)) return 0;
    if (len == 0 || entry_offset >= len) return 0;

    u8 *dst = (u8 *)MWP_LOAD_ADDR;
    u32 got = prog_load_slot(slot, dst, PROG_MAX_BYTES);
    /* Exactly the whole program or no program at all: the entry point
     * lives somewhere inside `len` bytes, and jumping into a region that
     * was only partly filled is how you execute whatever RAM happened to
     * contain. (prog_load_slot() already returns 0 for any short read;
     * this check is the belt to that function's suspenders.) */
    if (got == 0 || got != len) return 0;
    mwp_load_error = 0; mwp_loaded_flags = 0; mwp_loaded_bytes = got;
    mwp_trailer_t tr;
    if (mwp_trailer_parse(dst, got, &tr)) {
        mwp_loaded_flags = tr.flags;                          /* a program with a trailer: icon/title are the kernel's business, not code */
        if (tr.min_abi > MWP_ABI_VERSION) { mwp_load_error = "That program needs a newer MiniWin."; return 0; }
        if (entry_offset >= tr.payload_len) return 0;
    }
    return (mwp_entry_fn)(MWP_LOAD_ADDR + entry_offset);
}

