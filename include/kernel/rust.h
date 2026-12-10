/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_KERNEL_RUST_H
#define MW_KERNEL_RUST_H
#include "kernel/types.h"

/* include/kernel/rust.h -- THE C <-> Rust boundary of MiniWin (1.1-alpha-15; Cargo.toml, src/lib.rs). This one header declares every function
 * and type that crosses it, in both directions; nothing else may cross. The crate is no_std, has no allocator and never unwinds.
 *   - Rust -> C : functions named mwrs_*, `#[no_mangle] pub extern "C"` in a .rs file next to the C of its subsystem (section 1);
 *   - C -> Rust : functions named mw_rust_*, defined in C and imported by Rust in an `extern "C" { ... }` block (section 2).
 * tools/test/check_rust_abi.py compares this file with the Rust sources (names, argument and return types, struct fields, noreturn) and
 * with the C definitions, and runs as part of build.sh, so a change on only one side does not build. int is i32, u32 is u32, `T *` is
 * `*mut T`, `const T *` is `*const T`, void is (), and a noreturn function is `-> !`.
 * The scheduler is src/kernel/sched/sched.rs (logic) + ffi.rs (these functions) + sched.h (the C side: contexts, timer, dispatcher). */

/* ---- 1. implemented in Rust, called from C ---- */

typedef struct { u32 state, prio, base_prio, quantum, runs, cpu_ticks_lo, cpu_ticks_hi, tag; } mwrs_task_info_t;

int  mwrs_sched_create(u32 prio, u32 quantum, u32 tag);       /* a new Ready task; its id, or -1 (table full) */
void mwrs_sched_exit(int id);
int  mwrs_sched_pick(void);                                    /* the next task to run (it becomes Running), -1 if none is Ready */
int  mwrs_sched_pick_mask(u32 exclude, u32 frame);              /* ... skipping the ids in `exclude` and the levels not due in desktop frame `frame` */
int  mwrs_sched_tick(void);                                    /* one timer tick; 1 = the running task used up its quantum */
void mwrs_sched_yield(int id);                                 /* the running task gives the CPU back (or was preempted) */
void mwrs_sched_sleep(int id, u32 ticks);
void mwrs_sched_block(int id, u32 obj);
int  mwrs_sched_wake(int id);
u32  mwrs_sched_wake_obj(u32 obj);
int  mwrs_sched_current(void);
u32  mwrs_sched_ticks(void);
int  mwrs_sched_info(int id, mwrs_task_info_t *out);          /* 0 ok, -1 no such task */
u32  mwrs_sched_max_tasks(void);

/* The physical page-frame manager (src/mm/pmm/): a bitmap and an owner map in the first frames of the managed range. A frame is an index from
 * the start of that range; src/mm/heap/mm.c turns indexes into addresses. Owner 0 is the kernel, 1.. the program windows. */
typedef struct { u32 total, free, reserved, foreign_frees; } mwrs_pmm_stats_t;

u32  mwrs_pmm_init(u8 *base, u32 nframes);                     /* the frames the tables took (>= 1), or 0 = range refused; the tables are at `base` */
int  mwrs_pmm_alloc(u32 n, u32 owner);                         /* n contiguous frames for `owner`: the first one's index, or -1 */
int  mwrs_pmm_free(u32 first, u32 n, u32 owner);               /* 1 = given back, 0 = refused (not a taken range), -1 = refused (somebody else's frames) */
u32  mwrs_pmm_owner_pages(u32 owner);
void mwrs_pmm_stats(mwrs_pmm_stats_t *out);
u32  mwrs_pmm_largest_run(void);                               /* the biggest allocation that would succeed now (walks the bitmap: not for hot paths) */
u32  mwrs_pmm_check(void);                                     /* recounts the tables against the running numbers; the disagreements, 0 = healthy */

/* ---- 2. implemented in C (src/arch/i386/irq/fatal.c), called from Rust ---- */

/* A Rust panic (src/kernel/debug/panic.rs) is a kernel bug: stop with a named error screen. `file` is not NUL-terminated. Never returns. */
__attribute__((noreturn)) void mw_rust_panic(const char *file, u32 len, u32 line);

#endif
