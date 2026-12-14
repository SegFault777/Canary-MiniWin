#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# MiniFiles open more than once (1.1-alpha-15-s): in a COPY of the image, boots, opens MiniFiles from the Start menu four times (a fifth must be refused with a sentence),
# goes into /progs in the first window and /etc in the second (separate folders), scrolls the list of the second, closes the front window and opens it again (it starts in /).
# Screenshots to look at:  /tmp/files_{1_first,2_second,3_four,4_fifth,5_reopened}.ppm
#   usage: tools/test/qemu_files.sh [image]
set -uo pipefail
cd "$(dirname "$0")/../.."
SRC=${1:-build/os-image.img}; IMG=/tmp/files_$$.img; cp "$SRC" "$IMG"
IMG="$IMG" tools/test/qemu_plain.sh "wait 26" "move 20 470" "click" "wait 1" "move 70 389" "click" "wait 3" "shot /tmp/files_1_first.ppm" \
    "move 160 130" "click" "click" "wait 2" "shot /tmp/files_1b_navigated.ppm" \
    "move 20 470" "click" "wait 1" "move 70 389" "click" "wait 3" "shot /tmp/files_2_second.ppm" \
    "move 20 470" "click" "wait 1" "move 70 389" "click" "wait 3" "move 20 470" "click" "wait 1" "move 70 389" "click" "wait 3" "shot /tmp/files_3_four.ppm" \
    "move 20 470" "click" "wait 1" "move 70 389" "click" "wait 3" "shot /tmp/files_4_fifth.ppm"
rm -f "$IMG"; echo "shots written: /tmp/files_*.ppm"
# Second part: open four, close the front one through File > Close and open one again, three times (the 18 KB of a closed window goes back to the heap and is taken again),
# then `mem` in MiniShell: the heap must be consistent with nothing refused. Shots: /tmp/files_{6_closed,7_again,8_mem}.ppm
IMG=/tmp/files2_$$.img; cp "$SRC" "$IMG"
OP='"move 20 470" "click" "wait 1" "move 70 389" "click" "wait 3"'
CLOSE3='"move 130 126" "click" "wait 1" "move 143 335" "click" "wait 2"'          # File > Close of the front (fourth) window
eval IMG="$IMG" tools/test/qemu_plain.sh '"wait 26"' $OP $OP $OP $OP $CLOSE3 '"shot /tmp/files_6_closed.ppm"' $OP $CLOSE3 $OP $CLOSE3 $OP '"shot /tmp/files_7_again.ppm"' \
    '"move 20 470" "click" "wait 1" "move 70 372" "click" "wait 4" "move 300 307" "click" "type mwtestpw" "key ret" "wait 1" "type mwtestpw" "key ret" "wait 2" "type mem" "key ret" "wait 2" "shot /tmp/files_8_mem.ppm"'
rm -f "$IMG"; echo "shots written: /tmp/files_*.ppm"
