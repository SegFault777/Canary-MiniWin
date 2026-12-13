#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# MiniShell open more than once (1.1-alpha-15-q): in a COPY of the image, boots, opens MiniShell from the desktop icon four times (a fifth must be refused with a sentence),
# `go /progs` in the first and `where` in the second (separate directories, the second is a plain user), closes the front window and opens it again (it starts empty), and runs
# `mem` in the first (heap and pages consistent, nothing refused). Six screenshots to look at:  /tmp/shells_{1_first,2_second,3_four,4_fifth,5_reopened,6_mem}.ppm
#   usage: tools/test/qemu_terminals.sh [image]
set -uo pipefail
cd "$(dirname "$0")/../.."
SRC=${1:-build/os-image.img}; IMG=/tmp/shells_$$.img; cp "$SRC" "$IMG"
IMG="$IMG" tools/test/qemu_plain.sh "wait 26" "move 50 202" "click" "click" "wait 4" "move 300 307" "click" "type mwtestpw" "key ret" "wait 1" "type mwtestpw" "key ret" "wait 2" \
    "type go /progs" "key ret" "type where" "key ret" "wait 1" "shot /tmp/shells_1_first.ppm" \
    "move 50 202" "click" "click" "wait 3" "move 330 331" "click" "type where" "key ret" "wait 1" "shot /tmp/shells_2_second.ppm" \
    "move 50 202" "click" "click" "wait 2" "move 50 202" "click" "click" "wait 2" "shot /tmp/shells_3_four.ppm" \
    "move 50 202" "click" "click" "wait 2" "shot /tmp/shells_4_fifth.ppm" \
    "move 610 163" "click" "wait 2" "move 50 202" "click" "click" "wait 3" "shot /tmp/shells_5_reopened.ppm" \
    "move 200 97" "click" "wait 1" "move 300 307" "click" "type mem" "key ret" "wait 2" "shot /tmp/shells_6_mem.ppm" >/dev/null 2>&1
rm -f "$IMG"; echo "shots written: /tmp/shells_*.ppm"
