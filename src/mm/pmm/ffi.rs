// SPDX-License-Identifier: GPL-3.0-only
//! The C view of the frame manager: one global `Pmm` and the `mwrs_pmm_*` functions of include/kernel/rust.h. They never unwind and never
//! block. The kernel is one CPU and every caller (the page allocator in src/mm/heap/mm.c) runs with the interrupt-time rules of the rest of
//! the kernel -- no allocation from an interrupt -- so a plain global is enough, as for the scheduler.
use crate::pmm::{layout, Free, Pmm, FRAME};
use core::cell::UnsafeCell;
use core::slice::from_raw_parts_mut;

#[repr(C)]
pub struct MwrsPmmStats {
    pub total: u32,
    pub free: u32,
    pub reserved: u32,
    pub foreign_frees: u32,
}

struct Global(UnsafeCell<Option<Pmm<'static>>>);
// SAFETY: single CPU, no use from interrupt handlers; see the module comment.
unsafe impl Sync for Global {}
static PMM: Global = Global(UnsafeCell::new(None));

fn p() -> &'static mut Option<Pmm<'static>> {
    // SAFETY: single CPU, never re-entered (see above).
    unsafe { &mut *PMM.0.get() }
}

/// Takes `nframes` frames starting at `base` (page aligned) as the managed range; the first frames of it become the tables. Returns how many
/// frames the tables took (>= 1), or 0 when the range was refused (null, not aligned, too small). Calling it again starts over.
#[no_mangle]
pub extern "C" fn mwrs_pmm_init(base: *mut u8, nframes: u32) -> u32 {
    let n = nframes as usize;
    if base.is_null() || (base as usize) & (FRAME - 1) != 0 || n < 8 {
        return 0;
    }
    let l = layout(n);
    // SAFETY: the caller owns the `nframes` frames at `base` (that is what it is handing over); the tables are at the start, they do not
    // overlap each other (the owner map starts where the bitmap's words end) and l.reserved < n keeps them inside the range.
    let (map, owner) = unsafe { (from_raw_parts_mut(base as *mut u32, l.map_words), from_raw_parts_mut(base.add(l.owner_off), n)) };
    match Pmm::new(map, owner, n) {
        Some(m) => {
            let r = m.reserved() as u32;
            *p() = Some(m);
            r
        }
        None => 0,
    }
}

/// `n` contiguous frames for `owner`: the index of the first one, or -1.
#[no_mangle]
pub extern "C" fn mwrs_pmm_alloc(n: u32, owner: u32) -> i32 {
    match p().as_mut().and_then(|m| m.alloc(n as usize, owner)) {
        Some(f) => f as i32,
        None => -1,
    }
}

/// Gives the frames back: 1 = done, 0 = refused (not a taken range of the managed frames), -1 = refused (they are somebody else's).
#[no_mangle]
pub extern "C" fn mwrs_pmm_free(first: u32, n: u32, owner: u32) -> i32 {
    match p().as_mut().map(|m| m.release(first as usize, n as usize, owner)) {
        Some(Free::Ok) => 1,
        Some(Free::Foreign) => -1,
        _ => 0,
    }
}

/// How many frames `owner` holds right now.
#[no_mangle]
pub extern "C" fn mwrs_pmm_owner_pages(owner: u32) -> u32 {
    p().as_ref().map_or(0, |m| m.held(owner))
}

#[no_mangle]
pub extern "C" fn mwrs_pmm_stats(out: *mut MwrsPmmStats) {
    if out.is_null() {
        return;
    }
    let s = match p().as_ref() {
        Some(m) => MwrsPmmStats { total: m.total() as u32, free: m.free() as u32, reserved: m.reserved() as u32, foreign_frees: m.foreign_frees },
        None => MwrsPmmStats { total: 0, free: 0, reserved: 0, foreign_frees: 0 },
    };
    // SAFETY: `out` is a caller-owned struct of this exact layout (include/kernel/rust.h, checked by tools/test/check_rust_abi.py).
    unsafe { out.write(s) }
}

/// The longest run of free frames (the biggest `mwrs_pmm_alloc` that can succeed now). It walks the bitmap, so it is not for hot paths.
#[no_mangle]
pub extern "C" fn mwrs_pmm_largest_run() -> u32 {
    p().as_ref().map_or(0, |m| m.largest_run() as u32)
}

/// Recounts the tables against the running numbers; the number of disagreements (0 = healthy).
#[no_mangle]
pub extern "C" fn mwrs_pmm_check() -> u32 {
    p().as_ref().map_or(0, |m| m.check())
}
