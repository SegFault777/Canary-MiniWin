#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# qemu_aarch64.sh [DISK.img] [SECONDS] [EXTRA QEMU ARGS...] -- boots MiniWin's AArch64 UEFI disk on QEMU's `virt` machine with AAVMF (EDK II). Serial output goes to /tmp/mw_a64_serial.log, QMP to
# /tmp/mw_a64_qmp.sock, a screenshot to /tmp/mw_a64_screen.png; stop it with: kill $(cat /tmp/mw_a64_qemu.pid)
# highmem=off keeps PCI's address windows below 4 GB (the drivers' addresses are 32 bits wide); ramfb gives the firmware a plain linear frame buffer (virtio-gpu offers Blt-only modes the kernel cannot draw into) with a 640x480 mode.
DISK=${1:-build-aarch64/os-image-uefi.img}; WAIT=${2:-25}; shift 2 2>/dev/null || shift $#
CODE=/usr/share/AAVMF/AAVMF_CODE.fd; VARS=/tmp/mw_a64_vars.fd
cp /usr/share/AAVMF/AAVMF_VARS.fd $VARS; rm -f /tmp/mw_a64_serial.log /tmp/mw_a64_qmp.sock
qemu-system-aarch64 -machine virt,highmem=off${MW_GIC:+,gic-version=$MW_GIC} -cpu cortex-a72 -m ${MW_RAM:-512} -display none -serial file:/tmp/mw_a64_serial.log -qmp unix:/tmp/mw_a64_qmp.sock,server,nowait \
    -drive if=pflash,format=raw,readonly=on,file=$CODE -drive if=pflash,format=raw,file=$VARS \
    -device ramfb \
    -drive file=$DISK,format=raw,if=none,id=d0 -device nvme,drive=d0,serial=miniwin \
    -netdev user,id=n0 -device e1000,netdev=n0,romfile= -device qemu-xhci -device usb-kbd -device usb-tablet "$@" -pidfile /tmp/mw_a64_qemu.pid -daemonize
sleep $WAIT
python3 tools/test/qmp_input.py /tmp/mw_a64_qmp.sock shot /tmp/mw_a64_screen.png
