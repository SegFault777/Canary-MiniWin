/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef HOST_STUB_SERIAL_H
#define HOST_STUB_SERIAL_H
#include "kernel/types.h"
/* A stand-in for src/drivers/serial/serial.h in the host tests that compile kernel files which only LOG through it: the real one writes to hardware. These count the calls instead. */
extern int host_serial_calls;
static inline void serial_puts(const char *s) { (void)s; host_serial_calls++; }
static inline void serial_putc(char c) { (void)c; }
static inline void serial_put_hex32(u32 v) { (void)v; }
static inline void serial_put_hex16(u16 v) { (void)v; }
static inline void serial_put_dec(u32 v) { (void)v; }
#endif
