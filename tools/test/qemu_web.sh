#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# MiniWeb open more than once (1.1-alpha-15-u): in a COPY of the image, boots, opens MiniWeb from the Start menu, loads /chunked in the first window and /evil1 in the second (tools/test/webserver.py
# must be running on port 80 of the host: `cd /tmp/www && python3 tools/test/webserver.py --port 80`), opens a third and a fourth, tries a fifth (refused: the owner comes up), then clicks the
# title bar and the task bar buttons back and forth: every window must show ITS page again. Then `mem` in MiniShell. Shots: /tmp/web_{1_first,2_second,4_four,5_back_to_1,6_back_to_2,7_mem}.ppm
#   usage: tools/test/qemu_web.sh [image]
set -uo pipefail
cd "$(dirname "$0")/../.."
SRC=${1:-build/os-image.img}; IMG=/tmp/web_$$.img; cp "$SRC" "$IMG"
a=("wait 26")
open(){ a+=("move 20 470" "click" "wait 1" "move 70 355" "click" "wait 4"); }
go(){ a+=("move $1 $2" "click"); for i in $(seq 1 45); do a+=("key backspace"); done; a+=("type $3" "key ret" "wait 6" "shot $4"); }
open; go 320 103 http://10.0.2.2/chunked /tmp/web_1_first.ppm
open; go 344 125 http://10.0.2.2/evil1 /tmp/web_2_second.ppm
open; open; a+=("shot /tmp/web_4_four.ppm")
open; a+=("shot /tmp/web_4b_fifth.ppm")
a+=("move 300 18" "click" "wait 3" "shot /tmp/web_5_back_to_1.ppm")
a+=("move 230 471" "click" "wait 3" "shot /tmp/web_6_back_to_2.ppm" "move 110 471" "click" "wait 3" "shot /tmp/web_6b_taskbar_1.ppm")
a+=("move 20 470" "click" "wait 1" "move 70 372" "click" "wait 4" "move 300 307" "click" "type mwtestpw" "key ret" "wait 1" "type mwtestpw" "key ret" "wait 2" "type mem" "key ret" "wait 2" "shot /tmp/web_7_mem.ppm")
IMG="$IMG" tools/test/qemu_plain.sh "${a[@]}"
cp "$SRC" "$IMG"
# Closing the owner (the front window's X button, at 629,37 for the second window): the first one takes over the engine with its own page. Shots: /tmp/web_8_closed.ppm
b=("wait 26"); a=("${b[@]}")
open; go 320 103 http://10.0.2.2/chunked /tmp/web_8a_first.ppm
open; a+=("move 629 37" "click" "wait 3" "shot /tmp/web_8_closed.ppm")
IMG="$IMG" tools/test/qemu_plain.sh "${a[@]}"
rm -f "$IMG"; echo "shots written: /tmp/web_*.ppm"
