/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_KERNEL_TYPES_H
#define MW_KERNEL_TYPES_H

/* include/kernel/types.h -- the fixed-width integer types the kernel (and the C half of the Rust boundary, kernel/rust.h) is written with.
 * (sdk/include/mwp_abi.h defines the same names for programs; the two are identical, which C11 allows.) */
typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;
typedef int             i32;
typedef unsigned long long u64;      /* 1.1-alpha-15-w: the 64-bit builds (x86-64, AArch64) and the UEFI loader use it; harmless on i386 */

#endif
