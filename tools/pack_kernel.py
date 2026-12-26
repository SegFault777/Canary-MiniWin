#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Packs kernel.bin for the disk (1.1-alpha-14): an 8-byte header + one LZ4 block.

    python3 tools/pack_kernel.py build/kernel.bin build/kernel.packed

    offset 0   u32  packed length (the LZ4 block that follows, in bytes)
    offset 4   u32  unpacked length (the size of kernel.bin)
    offset 8        the LZ4 block (plain LZ4 block format; the last sequence is literals only)

src/arch/i386/boot/stage2.asm reads this to 0x10000 (low memory, only a staging area now), switches to protected mode and unpacks it to 0x900000, where
linker/i386/link.ld links the kernel. Why: below 1 MB there is room for ~560 KB of kernel including .bss; up there it only has to fit in the
512 KB the disk reserves for it *packed* (see src/arch/i386/mm/memmap.h MW_KERNEL_BASE/END). Compresses with tools/lz4opt.py; the round trip is checked with the reference decoder of tools/gen_hangul_font.py."""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_hangul_font as ghf
import lz4opt

def branch_filter(data, forward):
    """Before compressing, the 32-bit operand of every byte that may be a call or jmp (E8/E9) is turned from relative into absolute: calls to one function
    then repeat, and LZ4 finds them (~18 KB of the kernel, 1.1-alpha-15-ah). Reversible for any bytes; src/arch/i386/boot/stage2.asm undoes it."""
    d = bytearray(data)
    n, i = len(d), 0
    while i + 5 <= n:
        if d[i] not in (0xE8, 0xE9):
            i += 1
            continue
        v = struct.unpack_from("<i", d, i + 1)[0]
        a = i + 5
        if forward:
            if -a <= v < n - a: v += a
            elif n - a <= v < n: v -= n
        else:
            if 0 <= v < n: v -= a
            elif -a <= v < 0: v += n
        struct.pack_into("<i", d, i + 1, v)
        i += 5
    return bytes(d)

def pack(raw, chain=96):
    filtered = branch_filter(raw, True)
    assert branch_filter(filtered, False) == raw, "branch filter round trip failed"
    packed = lz4opt.compress(filtered, chain=chain)            # an optimal parse: ~13 KB smaller than the greedy one (1.1-alpha-15-aa)
    assert ghf.lz4_decompress(packed, len(raw)) == filtered, "LZ4 round trip failed"
    return struct.pack("<II", len(packed), len(raw)) + packed

if __name__ == "__main__":
    raw = open(sys.argv[1], "rb").read()
    out = pack(raw)
    open(sys.argv[2], "wb").write(out)
    print("  kernel packed: %d -> %d bytes (%.0f%%)" % (len(raw), len(out), 100.0 * len(out) / len(raw)))
