#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# build_uefi.sh ARCH OUT.EFI -- builds MiniWin's UEFI boot loader (src/boot/uefi/loader.c + src/arch/ARCH/boot/handoff.c) as a PE32+ EFI application.
#   ARCH = x86_64 (BOOTX64.EFI)   or   aarch64 (BOOTAA64.EFI)
# Needs clang and lld-link (apt install clang lld). No EDK II, no gnu-efi: src/boot/uefi/efi.h holds the few definitions the loader uses.
set -euo pipefail
cd "$(dirname "$0")/.."
ARCH=${1:?usage: build_uefi.sh x86_64|aarch64 OUT.EFI}
OUT=${2:?usage: build_uefi.sh x86_64|aarch64 OUT.EFI}
BUILD=${BUILD:-build}
mkdir -p "$BUILD/uefi-$ARCH"
case "$ARCH" in
    x86_64);;
    aarch64);;
    *) echo "ERROR: unknown architecture $ARCH" >&2; exit 1;;
esac
CF="--target=$ARCH-unknown-windows -ffreestanding -fshort-wchar -fno-stack-protector -fno-builtin -fno-pic -mno-red-zone -Os -Wall -Wextra -Isrc -Iinclude"
[ "$ARCH" = aarch64 ] && CF="--target=aarch64-unknown-windows -ffreestanding -fshort-wchar -fno-stack-protector -fno-builtin -Os -Wall -Wextra -Isrc -Iinclude"
clang $CF -c src/boot/uefi/loader.c -o "$BUILD/uefi-$ARCH/loader.o"
clang $CF -c "src/arch/$ARCH/boot/handoff.c" -o "$BUILD/uefi-$ARCH/handoff.o"
MACHINE=x64; [ "$ARCH" = aarch64 ] && MACHINE=arm64
lld-link /nodefaultlib /subsystem:efi_application /entry:efi_main /machine:$MACHINE /align:4096 /base:0x10000000 /out:"$OUT" "$BUILD/uefi-$ARCH/loader.o" "$BUILD/uefi-$ARCH/handoff.o" >/dev/null
echo "  UEFI loader ($ARCH): $(stat -c%s "$OUT") bytes -> $OUT"
