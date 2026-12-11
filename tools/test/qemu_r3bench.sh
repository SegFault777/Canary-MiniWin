#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# What a ring-3 system call costs: installs sdk/examples/r3bench.c into a COPY of the image, boots it in QEMU, runs it from MiniShell and prints the line
# the program writes to the serial port ("R3BENCH null=.. obuf=.. str=.. alloc=..", ticks per call, loop cost taken out).
#   usage: tools/test/qemu_r3bench.sh [image] [icount|tcg]      icount (default): `-icount shift=0`, rdtsc = guest instructions, repeatable to the digit;
#                                                              tcg: QEMU's own time, noisy, but the way a person sees it
# (There is no KVM in the build sandbox, so neither number is a cycle count of a real CPU: use icount to compare two builds, and a real machine
# or VM with KVM to see what the change is worth there.)
set -uo pipefail
cd "$(dirname "$0")/../.."
SRC=${1:-build/os-image.img}; MODE=${2:-icount}
IMG=/tmp/r3bench_$$.img; cp "$SRC" "$IMG"
sdk/install.sh sdk/examples/r3bench.c R3BENCH.MWP "$IMG" >/dev/null || { echo "install failed"; exit 1; }
WAIT=35
[ "$MODE" = icount ] && { export QEMU_EXTRA="-icount shift=0,sleep=off"; WAIT=170; }       # the desktop frames cost far more instructions than the program: icount runs slowly
IMG="$IMG" tools/test/qemu_plain.sh "wait 28" "move 50 202" "click" "click" "wait 4" "move 300 307" "click" "type mwtestpw" "key ret" "wait 1" "type mwtestpw" "key ret" "wait 2" \
    "type run r3bench.mwp" "key ret" "wait $WAIT" "shot /tmp/r3bench_$MODE.ppm" >/dev/null 2>&1
grep -a "R3BENCH" /tmp/serial_plain.log | tail -1 || echo "no R3BENCH line (see /tmp/serial_plain.log)"
rm -f "$IMG"
