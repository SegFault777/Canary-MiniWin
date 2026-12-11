/* SPDX-License-Identifier: GPL-3.0-only */
/* @mwp title: R3Bench */
/* @mwp abi: 3 */
/* @mwp ring3 */
/* @mwp instances: single */
/* r3bench.c -- how much a ring-3 program pays to ask the kernel for something (SDK example, 1.1-alpha-15-o). It times, with rdtsc, a loop of
 * `int 0x80` calls of four kinds and prints the cost of ONE call (the loop's own cost taken out), in its window and on the serial port
 * ("R3BENCH ..."), so a change to the entry path can be judged by a number:
 *   null       SCREEN_W: the kernel does nothing, this is the entry + exit of the call (pushal, segments, dispatch, popal, iret)
 *   out buf    MOUSE_POLL: one output buffer (12 bytes) the kernel checks with pg_user_ok() first
 *   string     SET_TITLE with a 24-letter string: r3_str() walks it page by page, then the kernel copies it
 *   alloc+free MEM_ALLOC + MEM_FREE of 64 bytes: two calls, page table work, a guard page
 * rdtsc counts what the machine counts: on real hardware cycles, in QEMU's TCG (no KVM) time -- and with `-icount shift=0` (tools/test/qemu_r3bench.sh)
 * guest instructions, which does not depend on the host's load, so the same build gives the same numbers every time.
 *   sdk/build.sh sdk/examples/r3bench.c        sdk/install.sh sdk/examples/r3bench.c R3BENCH.MWP */
#include "../include/miniwin.h"

static inline u32 tsc(void) { u32 lo, hi; __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi)); return lo; }
static inline int sc(int n, int a, int b, int c) { int r; __asm__ volatile ("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory", "cc"); return r; }

/* The timer takes the CPU away every few milliseconds and the desktop draws a frame: a plain average over a long loop would include that. So the
 * calls are timed in short batches and the SMALLEST batch counts: a batch the scheduler did not interrupt shows the cost of the calls alone. */
#define BENCH(fn, batch, batches, body) \
    static u32 fn(void) { u32 best = 0xFFFFFFFFu; for (int k = 0; k < (batches); k++) { u32 t = tsc(); for (int i = 0; i < (batch); i++) { body; } u32 d = tsc() - t; if (d < best) best = d; } return best * 10u / (batch); }
static const char text24[] = "abcdefghijklmnopqrstuvwx";

/* The loops write nothing to memory: the program's code and data share pages, and QEMU's TCG throws its translation of a page away at every store into
 * a page it has translated (self-modifying code), which would make an empty loop cost hundreds of ticks. */
BENCH(b_empty, 200, 40, __asm__ volatile (""))
BENCH(b_null,  200, 40, sc(MW_SYS_SCREEN_W, 0, 0, 0))
BENCH(b_obuf,  200, 40, int m[3]; sc(MW_SYS_MOUSE_POLL, (int)m, 0, 0))
BENCH(b_str,   200, 40, sc(MW_SYS_SET_TITLE, (int)text24, 0, 0))
BENCH(b_alloc,  10, 40, int p = sc(MW_SYS_MEM_ALLOC, 64, 0, 0); sc(MW_SYS_MEM_FREE, p, 0, 0))
static u32 sub(u32 a, u32 b) { return a > b ? a - b : 0; }

/* the numbers are in TENTHS of a tick, so that a cost of 87.4 is not shown as 87 */
static void tenths(char *dst, int *l, u32 v) { char t[16]; mw_append(dst, l, mw_itoa((int)(v / 10), t)); mw_append(dst, l, "."); mw_append(dst, l, mw_itoa((int)(v % 10), t)); }

static void progress(const char *what, u32 v) { char b[48]; int n = 0; b[0] = 0; mw_append(b, &n, "R3BENCH-PART "); mw_append(b, &n, what); mw_append(b, &n, " "); tenths(b, &n, v); sys.log(b); }

void mwp_entry(void) {
    u32 r[4], loop_cost;                                         /* no globals: a ring-3 program has no .bss */
    for (int pass = 0; pass < 2; pass++) {                       /* the first pass warms the TLB and the caches; the second one is kept */
        loop_cost = b_empty(); progress("empty", loop_cost);
        r[0] = sub(b_null(), loop_cost); progress("null", r[0]); r[1] = sub(b_obuf(), loop_cost); progress("obuf", r[1]);
        r[2] = sub(b_str(), loop_cost); progress("str", r[2]); r[3] = sub(b_alloc(), loop_cost); progress("alloc", r[3]);
    }
    static const char *const name[4] = { "null call", "out buffer", "string", "alloc + free" };
    char line[96]; int l = 0; line[0] = 0;
    mw_append(line, &l, "R3BENCH null="); tenths(line, &l, r[0]); mw_append(line, &l, " obuf="); tenths(line, &l, r[1]);
    mw_append(line, &l, " str="); tenths(line, &l, r[2]); mw_append(line, &l, " alloc="); tenths(line, &l, r[3]);
    sys.log(line);
    for (;;) {
        mw_fill_screen(mw_ui_color(MW_TH_FACE));
        mw_text(8, 8, "ring-3 system call cost (ticks per call)", mw_ui_color(MW_TH_TEXT));
        for (int i = 0; i < 4; i++) {
            char b[48]; int n = 0; b[0] = 0;
            mw_append(b, &n, name[i]); mw_append(b, &n, ": "); tenths(b, &n, r[i]);
            mw_text(8, 32 + i * 18, b, mw_ui_color(MW_TH_TEXT));
        }
        mw_text(8, 116, "ESC quits", mw_ui_color(MW_TH_SHADOW));
        sys.present();
        if (sys.key_poll() == 27) return;
    }
}
