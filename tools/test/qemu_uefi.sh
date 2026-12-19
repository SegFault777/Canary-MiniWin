#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# qemu_uefi.sh [DISK.img] [SECONDS] [EXTRA QEMU ARGS...] -- boots MiniWin's UEFI disk under QEMU + OVMF (x86-64), waits, writes /tmp/mw_uefi_serial.log (the loader's and the kernel's serial output) and
# a screenshot /tmp/mw_uefi_screen.png, and leaves QEMU's monitor at /tmp/mw_uefi_mon.sock for the caller (kill it with: kill $(cat /tmp/mw_uefi_qemu.pid)).
DISK=${1:-build-x86_64/os-image-uefi.img}; WAIT=${2:-25}; shift 2 2>/dev/null || shift $#
OVMF=${OVMF_CODE:-/usr/share/OVMF/OVMF_CODE_4M.fd}; VARS=/tmp/mw_uefi_vars.fd
cp /usr/share/OVMF/OVMF_VARS_4M.fd $VARS; rm -f /tmp/mw_uefi_serial.log /tmp/mw_uefi_mon.sock /tmp/mw_uefi_qmp.sock
qemu-system-x86_64 -machine q35 -m ${MW_RAM:-256} -display none -serial file:/tmp/mw_uefi_serial.log -monitor unix:/tmp/mw_uefi_mon.sock,server,nowait \
    -drive if=pflash,format=raw,readonly=on,file=$OVMF -drive if=pflash,format=raw,file=$VARS \
    -drive file=$DISK,format=raw,if=none,id=d0 -device ich9-ahci,id=ahci -device ide-hd,drive=d0,bus=ahci.0 \
    -qmp unix:/tmp/mw_uefi_qmp.sock,server,nowait -device qemu-xhci -device usb-kbd -device usb-tablet "$@" -pidfile /tmp/mw_uefi_qemu.pid -daemonize
sleep $WAIT
python3 - <<'PY'
import socket, time
from PIL import Image
s = socket.socket(socket.AF_UNIX); s.connect('/tmp/mw_uefi_mon.sock'); time.sleep(0.3); s.recv(65536)
s.send(b'screendump /tmp/mw_uefi_screen.ppm\n'); time.sleep(1.5)
Image.open('/tmp/mw_uefi_screen.ppm').save('/tmp/mw_uefi_screen.png')
PY
