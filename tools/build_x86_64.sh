#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# build_x86_64.sh -- builds the 64-bit kernel and the UEFI disk that boots it (1.1-alpha-15-w).
#   BUILD=build64 tools/build_x86_64.sh     (default: build-x86_64)
# Output in $BUILD: kernel64.elf, KERNEL.BIN (the flat binary the UEFI loader copies to 0x900000), BOOTX64.EFI, os-image-uefi.img (GPT disk: ESP + the MiniWin volume).
# The sources are the same as the 32-bit kernel's: the places that differ are `#ifdef MW_X86_64` in the arch files (src/arch/i386/**) or live in src/arch/x86_64/. The user programs
# and the compat runtime stay 32-bit (they run in compatibility mode), so ./build.sh must have run first (generated/include/compat_rt_blob.h, build/os-image.img).
set -e
cd "$(dirname "$0")/.."
tools/check_tools.sh uefi || exit 1
BUILD=${BUILD:-build-x86_64}
mkdir -p $BUILD
[ -f generated/include/compat_rt_blob.h ] || { echo "ERROR: run ./build.sh first (it makes generated/include/compat_rt_blob.h and build/os-image.img)"; exit 1; }
THEME_FLAG="-DMW_THEME_FILE=\\\"ui/themes/${THEME:-classic}.h\\\""
# -mcmodel=small: every address is below 4 GB (code at 0x900000, the identity map ends at 4 GB). The pointer<->int cast warnings are off on purpose: the kernel keeps that
# invariant (and checks it at boot: kernel_boot() refuses an address above 4 GB), which is what lets the drivers keep their u32 addresses.
KCFLAGS="-m64 -DMW_X86_64=1 -mcmodel=small -mno-red-zone -mno-sse -mno-mmx -mno-80387 -ffreestanding -fno-pie -fno-stack-protector -nostdlib -nostdinc -mpreferred-stack-boundary=3 -Wall -Wextra -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -Os -Isrc -Igenerated/include -Iinclude -I. -ffunction-sections -fdata-sections"
echo "[1/5] Kernel entry (long mode)..."
nasm -f elf64 src/arch/x86_64/entry/kentry.asm -o $BUILD/kentry.o
echo "[2/5] Compiling the kernel (64-bit)..."
eval gcc $KCFLAGS $THEME_FLAG $EXTRA_CFLAGS -c src/init/main.c -o $BUILD/kernel.o
rm -rf $BUILD/obj; MODOBJS=""
for f in $(find src -name '*.c' ! -path src/init/main.c ! -name compat_rt.c ! -path 'src/boot/*' ! -path 'src/arch/aarch64/*' ! -path src/arch/x86_64/boot/handoff.c | sort); do
    o=$BUILD/obj/${f#src/}.o; mkdir -p $(dirname $o)
    eval gcc $KCFLAGS $THEME_FLAG $EXTRA_CFLAGS -c $f -o $o || exit 1
    MODOBJS="$MODOBJS $o"
done
echo "[3/5] The Rust half (x86_64-miniwin)..."
MW_RUST_TARGET=x86_64-miniwin BUILD=$BUILD tools/build_rust.sh $BUILD/libmwrs.a
echo "[4/5] Linking..."
ld -m elf_x86_64 -T linker/x86_64/link.ld -nostdlib --gc-sections -o $BUILD/kernel64.elf $BUILD/kentry.o $BUILD/kernel.o $MODOBJS $BUILD/libmwrs.a
objcopy -O binary $BUILD/kernel64.elf $BUILD/KERNEL.BIN
BSS_VMA=$(objdump -h $BUILD/kernel64.elf | awk '/\.bss/ { print $4 }'); BSS_SIZE=$(objdump -h $BUILD/kernel64.elf | awk '/\.bss/ { print $3 }')
python3 - "$BSS_VMA" "$BSS_SIZE" <<'PY'
import sys
vma, size = int(sys.argv[1], 16), int(sys.argv[2], 16)
end = 0xB00000
print("  kernel region 0x900000 - 0x%X; .bss spans 0x%X - 0x%X (%d bytes); headroom %d bytes" % (end, vma, vma + size, size, end - vma - size))
if vma + size > end: print("ERROR: the kernel (with .bss) does not fit its region"); sys.exit(1)
PY
echo "  KERNEL.BIN: $(stat -c%s $BUILD/KERNEL.BIN) bytes"
echo "[5/5] UEFI loader and disk..."
tools/build_uefi.sh x86_64 $BUILD/BOOTX64.EFI 2>&1 | grep -v 'align specified'
python3 tools/mk_uefi_disk.py $BUILD/os-image-uefi.img ${MW_POISON:+--poison} --loader $BUILD/BOOTX64.EFI --kernel $BUILD/KERNEL.BIN --volume build/os-image.img
echo "Build complete: $BUILD/os-image-uefi.img"
