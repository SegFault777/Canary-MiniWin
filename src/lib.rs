// SPDX-License-Identifier: GPL-3.0-only
//! MiniWin's Rust half (1.1-alpha-15): `no_std`, no `alloc`.
//!
//! The files sit next to the C of their subsystem (`src/kernel/sched/`, `src/lib/bitmap/`, ...); this crate root only lists them.
//! The C side calls the `extern "C"` functions named `mwrs_*`, declared in `include/kernel/rust.h`.
//! `cargo test` runs the unit tests on the host (the crate is `no_std` only when built for the kernel).
#![cfg_attr(not(test), no_std)]

#[path = "lib/bitmap/bitmap.rs"]
pub mod bitmap;

#[path = "kernel/sched/sched.rs"]
pub mod sched;

#[path = "kernel/sched/ffi.rs"]
mod sched_ffi;

#[cfg(not(test))]
#[path = "kernel/debug/panic.rs"]
mod panic;
