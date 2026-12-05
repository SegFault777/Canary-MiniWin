// SPDX-License-Identifier: GPL-3.0-only
//! The panic handler of the Rust half: a Rust panic is a kernel bug, and the kernel already knows how to stop with a named error screen.
//! It hands the file and line to the C function `mw_rust_panic` (declared in include/kernel/rust.h, defined in src/arch/i386/irq/fatal.c), which never returns.
use core::panic::PanicInfo;

extern "C" {
    fn mw_rust_panic(file: *const u8, file_len: u32, line: u32) -> !;
}

#[panic_handler]
fn panic(info: &PanicInfo) -> ! {
    let (file, line) = match info.location() {
        Some(l) => (l.file(), l.line()),
        None => ("?", 0),
    };
    // SAFETY: the C function takes a pointer and a length (no NUL needed), reads them at once and stops the machine.
    unsafe { mw_rust_panic(file.as_ptr(), file.len() as u32, line) }
}
