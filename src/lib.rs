// SPDX-License-Identifier: GPL-3.0-only
//! MiniWin's Rust half (1.1-alpha-15): `no_std`, no `alloc`.
//!
//! The files sit next to the C of their subsystem (`src/kernel/sched/`, `src/mm/pmm/`, `src/lib/bitmap/`, ...); this crate root only lists them.
//! The C side calls the `extern "C"` functions named `mwrs_*`, declared in `include/kernel/rust.h`.
//! `cargo test --lib` runs the unit tests on the host (the crate is `no_std` only when built for the kernel; plain `cargo test` also builds the
//! library without a panic handler and fails, so use `--lib`). tools/test/check_rust_abi.py keeps include/kernel/rust.h and these files in step.
#![cfg_attr(not(test), no_std)]

#[path = "lib/bitmap/bitmap.rs"]
pub mod bitmap;

#[path = "mm/pmm/pmm.rs"]
pub mod pmm;

#[path = "mm/pmm/ffi.rs"]
mod pmm_ffi;

#[path = "kernel/sched/sched.rs"]
pub mod sched;

#[path = "kernel/sched/ffi.rs"]
mod sched_ffi;

#[cfg(not(test))]
#[path = "kernel/debug/panic.rs"]
mod panic;
