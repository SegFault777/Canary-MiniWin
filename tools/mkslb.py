#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""mkslb.py LIB.elf LIB.slb -- turns a library linked at 0 with --emit-relocs into a .slb (format: sdk/include/mw_slb.h)."""
import struct
import sys

SHT_PROGBITS, SHT_SYMTAB, SHT_NOBITS, SHT_REL, SHF_ALLOC = 1, 2, 8, 9, 2
R_386_32, R_386_PC32, R_386_PLT32, SHN_ABS = 1, 2, 4, 0xFFF1


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    e = open(sys.argv[1], "rb").read()
    if e[:6] != b"\x7fELF\x01\x01":
        sys.exit("mkslb: not a 32-bit ELF file")
    shoff = struct.unpack_from("<I", e, 32)[0]
    entsize, num = struct.unpack_from("<HH", e, 46)
    sec = [struct.unpack_from("<10I", e, shoff + i * entsize) for i in range(num)]  # name,type,flags,addr,off,size,link,info,align,ent
    alloc = [s for s in sec if s[2] & SHF_ALLOC and s[5]]
    img_end = max([s[3] + s[5] for s in alloc if s[1] != SHT_NOBITS], default=0)
    mem_end = max([s[3] + s[5] for s in alloc], default=0)
    img = bytearray(img_end)
    for s in alloc:
        if s[1] != SHT_NOBITS:
            img[s[3]:s[3] + s[5]] = e[s[4]:s[4] + s[5]]
    symtab = next(s for s in sec if s[1] == SHT_SYMTAB)
    stroff = sec[symtab[6]][4]
    syms = [struct.unpack_from("<IIIBBH", e, symtab[4] + i * 16) for i in range(symtab[5] // 16)]  # name,value,size,info,other,shndx

    def name_of(s):
        return e[stroff + s[0]:e.index(b"\0", stroff + s[0])].decode()

    relocs = []
    for r in sec:
        if r[1] != SHT_REL or not sec[r[7]][2] & SHF_ALLOC:
            continue
        for i in range(r[5] // 8):
            at, info = struct.unpack_from("<II", e, r[4] + i * 8)
            kind, sym = info & 0xFF, syms[info >> 8]
            if kind == R_386_32:
                if sym[5] != SHN_ABS:
                    relocs.append(at)
            elif kind not in (R_386_PC32, R_386_PLT32):
                sys.exit(f"mkslb: relocation type {kind} is not supported (compile with -fno-pic)")
    exports = []
    for s in syms:
        bind, typ = s[3] >> 4, s[3] & 15
        # global functions and variables of the library's own, not hidden, not starting with "_"
        if bind == 1 and typ in (1, 2) and 0 < s[5] < num and (s[4] & 3) == 0 and not name_of(s).startswith("_"):
            if len(name_of(s).encode()) > 27:
                sys.exit(f"mkslb: the name {name_of(s)} is longer than 27 bytes")
            exports.append((name_of(s), s[1]))
    exports.sort()
    out = struct.pack("<6I", 0x424C534D, 1, len(img), mem_end, len(relocs), len(exports)) + bytes(img)
    out += b"".join(struct.pack("<I", r) for r in relocs)
    out += b"".join(struct.pack("<28sI", n.encode(), v) for n, v in exports)
    open(sys.argv[2], "wb").write(out)
    print(f"  mkslb: {len(out)} bytes, {len(exports)} exports, {len(relocs)} relocations")


if __name__ == "__main__":
    main()
