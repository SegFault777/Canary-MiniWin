#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# build_aarch64.sh -- builds the AArch64 kernel and the UEFI disk that boots it on QEMU's `virt` machine (1.1-alpha-15-x).
#   BUILD=build-aarch64 tools/build_aarch64.sh
# Output in $BUILD: kernel-a64.elf, KERNEL.BIN (the flat binary the UEFI loader copies to 0x40900000), BOOTAA64.EFI, os-image-uefi.img (GPT disk: ESP + the MiniWin volume).
# Same sources as the x86 kernels; the places that differ are `#ifdef MW_AARCH64` in the arch files (src/arch/i386/**) or live in src/arch/aarch64/. Needs aarch64-linux-gnu-gcc and
# ./build.sh to have run once (the volume image build/os-image.img). Programs are x86 code and are not part of this kernel.
set -e
cd "$(dirname "$0")/.."
tools/check_tools.sh aarch64 || exit 1
BUILD=${BUILD:-build-aarch64}
CROSS=${CROSS:-aarch64-linux-gnu-}
mkdir -p $BUILD
[ -f build/os-image.img ] || { echo "ERROR: run ./build.sh first (it makes build/os-image.img, the MiniWin volume)"; exit 1; }
THEME_FLAG="-DMW_THEME_FILE=\\\"ui/themes/${THEME:-classic}.h\\\""
# -mgeneral-regs-only: no FP/SIMD registers in kernel code. -mstrict-align: the code runs with the MMU off for a moment (kentry.S) and device memory faults on unaligned accesses.
# The pointer<->int cast warnings are off for the same reason as on x86-64: every address the kernel uses is below 4 GB (RAM on virt is 0x40000000 and up, at most ~3 GB with highmem=off).
KCFLAGS="-DMW_AARCH64=1 -ffreestanding -fno-pic -fno-pie -fno-stack-protector -nostdlib -nostdinc -mgeneral-regs-only -mstrict-align -mno-outline-atomics -Wall -Wextra -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -Os -Isrc -Igenerated/include -Iinclude -I. -ffunction-sections -fdata-sections"
echo "[1/5] Kernel entry..."
${CROSS}gcc -DMW_AARCH64=1 -c src/arch/aarch64/entry/kentry.S -o $BUILD/kentry.o
echo "[2/5] Compiling the kernel (AArch64)..."
eval ${CROSS}gcc $KCFLAGS $THEME_FLAG $EXTRA_CFLAGS -c src/init/main.c -o $BUILD/kernel.o
rm -rf $BUILD/obj; MODOBJS=""
for f in $(find src -name '*.c' ! -path src/init/main.c ! -name compat_rt.c ! -path 'src/boot/*' ! -path 'src/arch/x86_64/*' ! -path src/arch/aarch64/boot/handoff.c | sort); do
    o=$BUILD/obj/${f#src/}.o; mkdir -p $(dirname $o)
    eval ${CROSS}gcc $KCFLAGS $THEME_FLAG $EXTRA_CFLAGS -c $f -o $o || exit 1
    MODOBJS="$MODOBJS $o"
done
echo "[3/5] The Rust half (aarch64-miniwin)..."
MW_RUST_TARGET=aarch64-miniwin BUILD=$BUILD tools/build_rust.sh $BUILD/libmwrs.a
echo "[4/5] Linking..."
${CROSS}ld -T linker/aarch64/link.ld -nostdlib --gc-sections -o $BUILD/kernel-a64.elf $BUILD/kentry.o $BUILD/kernel.o $MODOBJS $BUILD/libmwrs.a
${CROSS}objcopy -O binary $BUILD/kernel-a64.elf $BUILD/KERNEL.BIN
python3 - $BUILD/kernel-a64.elf $CROSS <<'PY'
import subprocess, sys
elf, cross = sys.argv[1], sys.argv[2]
out = subprocess.check_output([cross + "objdump", "-h", elf], text=True).split("\n")
bss = [l.split() for l in out if " .bss" in l][0]
vma, size = int(bss[3], 16), int(bss[2], 16)
end = 0x40B00000
print("  kernel region 0x40900000 - 0x%X; .bss spans 0x%X - 0x%X (%d bytes); headroom %d bytes" % (end, vma, vma + size, size, end - vma - size))
if vma + size > end: print("ERROR: the kernel (with .bss) does not fit its region"); sys.exit(1)
PY
echo "  KERNEL.BIN: $(stat -c%s $BUILD/KERNEL.BIN) bytes"
echo "[5/5] UEFI loader and disk..."
tools/build_uefi.sh aarch64 $BUILD/BOOTAA64.EFI 2>&1 | grep -v 'align specified'
python3 tools/mk_uefi_disk.py $BUILD/os-image-uefi.img ${MW_POISON:+--poison} --loader $BUILD/BOOTAA64.EFI --loader-name BOOTAA64.EFI --kernel $BUILD/KERNEL.BIN --volume build/os-image.img
echo "Build complete: $BUILD/os-image-uefi.img"
