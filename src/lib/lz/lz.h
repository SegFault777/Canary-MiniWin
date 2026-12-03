/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef LZ_H
#define LZ_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"

/* lz.h -- a tiny decoder for the standard LZ4 *block* format (token: high nibble = literal count, low nibble =
 * match length - 4, either one extended by 255-run bytes; literals; 16-bit little-endian match offset). It exists
 * so big read-only tables (today: the 245,784-byte Korean font) can ride in the kernel image compressed and be
 * inflated into high memory at boot -- the image has a hard 512KB budget, high memory does not.
 *
 * Hostile-input safe on purpose: every copy is bounds-checked against both buffers, so a damaged table fails the
 * decode instead of scribbling over a neighbour. Returns the number of bytes produced, or 0 on any error
 * (truncated input, offset pointing before the start of the output, output would exceed dstcap).
 * Overlapping matches (offset < length, the classic run-length trick) are copied byte by byte, as the format wants. */
u32 lz4_block_decode(const u8 *src, u32 srclen, u8 *dst, u32 dstcap);

#endif
