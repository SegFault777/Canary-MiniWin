// SPDX-License-Identifier: GPL-3.0-only
//! The C view of the scheduler: one global `Sched`, and `mwrs_sched_*` functions that never unwind and never block.
//! Declared in include/kernel/rust.h. The kernel is single-CPU and the C side only calls these with interrupts off, or from the timer
//! interrupt itself (which cannot interrupt kernel code), so a plain global is enough -- no lock.
use crate::sched::{Sched, State, MAX_TASKS};
use core::cell::UnsafeCell;

struct Global(UnsafeCell<Sched>);
// SAFETY: single CPU; see the module comment.
unsafe impl Sync for Global {}
static SCHED: Global = Global(UnsafeCell::new(Sched::new()));

fn s() -> &'static mut Sched {
    // SAFETY: single CPU, never re-entered (see above).
    unsafe { &mut *SCHED.0.get() }
}

#[no_mangle]
pub extern "C" fn mwrs_sched_create(prio: u32, quantum: u32, tag: u32) -> i32 {
    s().create(prio.min(255) as u8, quantum, tag).unwrap_or(-1)
}
#[no_mangle]
pub extern "C" fn mwrs_sched_exit(id: i32) {
    s().exit(id)
}
#[no_mangle]
pub extern "C" fn mwrs_sched_pick() -> i32 {
    s().pick().unwrap_or(-1)
}
/// The next task, skipping the ids whose bit is set in `exclude` and the levels that are not due in desktop frame `frame`.
#[no_mangle]
pub extern "C" fn mwrs_sched_pick_mask(exclude: u32, frame: u32) -> i32 {
    s().pick_mask(exclude, frame).unwrap_or(-1)
}
/// One timer tick; returns 1 when the running task used up its quantum.
#[no_mangle]
pub extern "C" fn mwrs_sched_tick() -> i32 {
    s().tick() as i32
}
#[no_mangle]
pub extern "C" fn mwrs_sched_yield(id: i32) {
    s().yield_task(id)
}
#[no_mangle]
pub extern "C" fn mwrs_sched_sleep(id: i32, ticks: u32) {
    s().sleep(id, ticks)
}
#[no_mangle]
pub extern "C" fn mwrs_sched_block(id: i32, obj: u32) {
    s().block(id, obj)
}
#[no_mangle]
pub extern "C" fn mwrs_sched_wake(id: i32) -> i32 {
    s().wake(id) as i32
}
#[no_mangle]
pub extern "C" fn mwrs_sched_wake_obj(obj: u32) -> u32 {
    s().wake_obj(obj)
}
#[no_mangle]
pub extern "C" fn mwrs_sched_current() -> i32 {
    s().current()
}
#[no_mangle]
pub extern "C" fn mwrs_sched_ticks() -> u32 {
    s().ticks
}

/// What `ps` shows about one task. `state` is 0 free, 1 ready, 2 running, 3 sleeping, 4 blocked; -1 returned for an unused id.
#[repr(C)]
pub struct MwrsTaskInfo {
    pub state: u32,
    pub prio: u32,
    pub base_prio: u32,
    pub quantum: u32,
    pub runs: u32,
    pub cpu_ticks_lo: u32,
    pub cpu_ticks_hi: u32,
    pub tag: u32,
}
#[no_mangle]
pub extern "C" fn mwrs_sched_info(id: i32, out: *mut MwrsTaskInfo) -> i32 {
    let t = match s().task(id) {
        Some(t) => t,
        None => return -1,
    };
    if out.is_null() {
        return -1;
    }
    let state = match t.state { State::Free => 0, State::Ready => 1, State::Running => 2, State::Sleeping => 3, State::Blocked => 4 };
    // SAFETY: the caller passes a pointer to one MwrsTaskInfo.
    unsafe {
        *out = MwrsTaskInfo {
            state, prio: t.prio as u32, base_prio: t.base_prio as u32, quantum: t.quantum, runs: t.runs,
            cpu_ticks_lo: t.cpu_ticks as u32, cpu_ticks_hi: (t.cpu_ticks >> 32) as u32, tag: t.tag,
        };
    }
    0
}
#[no_mangle]
pub extern "C" fn mwrs_sched_max_tasks() -> u32 {
    MAX_TASKS as u32
}
