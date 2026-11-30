/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_KERNEL_RUST_H
#define MW_KERNEL_RUST_H

/* include/kernel/rust.h -- the C side of MiniWin's Rust half (1.1-alpha-15; Cargo.toml, src/lib.rs). Every function here is
 * `extern "C"` in a .rs file next to the C of its subsystem; the crate is no_std, has no allocator and never unwinds.
 * The scheduler is src/kernel/sched/sched.rs (logic) + ffi.rs (these functions) + sched.h (the C side: contexts, timer, dispatcher). */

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

#endif
