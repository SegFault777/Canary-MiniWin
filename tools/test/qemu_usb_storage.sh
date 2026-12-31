#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# End to end: a USB stick on QEMU's xHCI model (or, with the argument `ehci` or `ohci`, on its EHCI or OHCI model). Boot 1 formats it, mounts it and copies a file onto it; the script then checks the bytes on the
# host side. Boot 2 (a fresh system, the same stick) mounts it WITHOUT formatting and copies the file off it into /home of the boot disk; the
# script checks that the bytes arrived there. The file is build/greeter.mwp (309 bytes of program), so "the same bytes" can be counted on the host. Needs: qemu-system-i386, python3. usage: tools/test/qemu_usb_storage.sh [xhci|ehci|ohci]   (about two minutes each)
set -u
cd "$(dirname "$0")/../.."
IMG=${IMG:-build/os-image.img}
HC=${1:-xhci}
case "$HC" in
    xhci) HCDEV="-device qemu-xhci" ; BUS="" ;;
    ehci) HCDEV="-device usb-ehci,id=ehci" ; BUS=",bus=ehci.0" ;;
    ohci) HCDEV="-device pci-ohci,id=ohci" ; BUS=",bus=ohci.0" ;;
    *) echo "usage: $0 [xhci|ehci|ohci]"; exit 2 ;;
esac
STICK=/tmp/mw_stick.img; BOOT=/tmp/mw_usb_boot.img
fail=0
check() { if eval "$2"; then echo "  ok    $1"; else echo "  FAIL  $1"; fail=$((fail+1)); fi; }
run() {   # run <steps...> : boot a fresh copy of the image with the stick
    cp "$IMG" $BOOT
    QEMU_EXTRA="$HCDEV -drive if=none,id=u0,file=$STICK,format=raw -device usb-storage$BUS,drive=u0" IMG=$BOOT timeout 300 bash tools/test/qemu_plain.sh "$@" >/dev/null 2>&1
}
SAMPLE=build/greeter.mwp
count_in() { python3 -c "import sys; print(open(sys.argv[1],'rb').read().count(open('$SAMPLE','rb').read()))" "$1"; }
ROOT_PW=(  "move 50 202" "click" "click" "wait 4" "move 300 307" "click" "type mwtestpw" "key ret" "wait 1" "type mwtestpw" "key ret" "wait 2" )
dd if=/dev/zero of=$STICK bs=1M count=8 status=none

echo "controller: $HC"
echo "boot 1: format, mount, copy"
run "wait 26" "${ROOT_PW[@]}" "type part format usb100" "key ret" "wait 3" "type YES" "key ret" "wait 10" "type part mount usb100" "key ret" "wait 5" \
    "type cp /progs/greeter/GREETER.MWP /mnt/usb100/G.MWP" "key ret" "wait 5" "type part check usb100" "key ret" "wait 5"
check "the serial log says the stick came up on the $HC controller" "grep -aq 'mass storage ready on $HC' /tmp/serial_plain.log"
check "the serial log names the drive"            "grep -aq 'mass storage usb1: QEMU QEMU HARDDISK, 16384 sectors' /tmp/serial_plain.log"
check "the stick holds an MWFS volume"            "grep -aq 'MWF2' $STICK"
check "the file name was written to the stick"    "grep -aq 'G.mwp' $STICK"
check "the file's 309 bytes are on the stick, once" "[ \$(count_in $STICK) -eq 1 ]"

echo "boot 2: a new system reads the same stick"
run "wait 26" "${ROOT_PW[@]}" "type part mount usb100" "key ret" "wait 5" "type cp /mnt/usb100/G.MWP /home/BACK.MWP" "key ret" "wait 6"
check "the file name BACK.MWP is on the boot disk"       "grep -aq 'BACK.mwp' $BOOT"
check "its 309 bytes arrived there: one more copy than before" "[ \$(count_in $BOOT) -eq \$((\$(count_in $IMG) + 1)) ]"

rm -f $STICK $BOOT
[ $fail -eq 0 ] && echo "usb storage ($HC): all checks passed" || echo "usb storage ($HC): $fail check(s) failed"
exit $fail
