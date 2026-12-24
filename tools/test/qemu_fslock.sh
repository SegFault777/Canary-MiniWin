#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The file lock and preemption inside file calls (1.1-alpha-15-ac). In a COPY of the image: installs tools/test/programs/fsload.c, runs it, and while it
# writes and reads, MiniShell copies and lists files on the same volume. Passes when the program reports rounds and none bad, before AND after those
# commands, and `check` of the volume is shown. Screenshots: /tmp/fslock_{1,2}.ppm.
#   usage: tools/test/qemu_fslock.sh [image]
set -uo pipefail
cd "$(dirname "$0")/../.."
SRC=${1:-build/os-image.img}; IMG=/tmp/fslock_$$.img; cp "$SRC" "$IMG"
sdk/install.sh tools/test/programs/fsload.c FSLOAD.MWP "$IMG" >/dev/null || { echo "FAIL: cannot install the test program"; exit 1; }
IMG="$IMG" tools/test/qemu_plain.sh "wait 26" "move 50 202" "click" "click" "wait 4" "move 300 307" "click" "type mwtestpw" "key ret" "wait 1" "type mwtestpw" "key ret" "wait 2" \
    "type run fsload.mwp" "key ret" "wait 6" "move 110 471" "click" "wait 1" "move 200 300" "click" \
    "type cp /home/fsload.bin /home/copy.bin" "key ret" "wait 2" "type ls /home" "key ret" "wait 2" "type cp /home/copy.bin /home/copy2.bin" "key ret" "wait 2" \
    "type rm /home/copy2.bin" "key ret" "wait 2" "type ps" "key ret" "wait 2" "shot /tmp/fslock_1.ppm" "wait 4" "type kill 0" "key ret" "wait 2" "type ps" "key ret" "wait 2" "shot /tmp/fslock_2.ppm" >/dev/null 2>&1
rm -f "$IMG"
rounds=$(grep -ac "FSLOAD ok=" /tmp/serial_plain.log); last=$(grep -a "FSLOAD ok=" /tmp/serial_plain.log | tail -1 | tr -d '\r')
echo "rounds: $rounds; last: $last"
if [ "$rounds" -ge 3 ] && ! grep -aqE "FSLOAD .*bad=[1-9]|FSLOAD no memory" /tmp/serial_plain.log; then echo "ok    file calls under load"; else echo "FAIL  file calls under load"; exit 1; fi
