#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Builds a shared library: tools/build_slb.sh mylib.c  ->  build/mylib.slb  (every global function and variable is exported; see sdk/include/mw_slb.h)
set -euo pipefail
cd "$(dirname "$0")/.."
[ $# -eq 1 ] || { echo "usage: tools/build_slb.sh <lib.c>"; exit 1; }
SRC="$1"; NAME="$(basename "$SRC" .c)"
mkdir -p build
gcc -m32 -ffreestanding -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-common -nostdlib -nostdinc \
    -Wall -Wextra -Os -I sdk/include -c "$SRC" -o "build/$NAME.slb.o"
ld -m elf_i386 -T linker/i386/slb_link.ld -nostdlib --emit-relocs -e 0 -o "build/$NAME.slb.elf" "build/$NAME.slb.o"
python3 tools/mkslb.py "build/$NAME.slb.elf" "build/$NAME.slb"
