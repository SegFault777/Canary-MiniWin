#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# `kill <id>` (1.1-alpha-15-aa): in a COPY of the image, boots, opens MiniShell, runs SPIN.MWP (a program that never gives the CPU back), lists it, ends it
# by its id and lists again. Screenshots to look at: /tmp/kill_{1_running,2_killed}.ppm -- the first shows SPIN's line in `ps`, the second "ended SPIN.MWP",
# "(no program is running)" and no SPIN button on the task bar. The ids are the scheduler's: the first program of a boot has id 0.
#   usage: tools/test/qemu_kill.sh [image]
set -uo pipefail
cd "$(dirname "$0")/../.."
SRC=${1:-build/os-image.img}; IMG=/tmp/kill_$$.img; cp "$SRC" "$IMG"
IMG="$IMG" tools/test/qemu_plain.sh "wait 26" "move 50 202" "click" "click" "wait 4" "move 300 307" "click" "type mwtestpw" "key ret" "wait 1" "type mwtestpw" "key ret" "wait 2" \
    "type run spin.mwp" "key ret" "wait 4" "move 110 471" "click" "wait 1" "move 200 300" "click" "type ps" "key ret" "wait 2" "shot /tmp/kill_1_running.ppm" \
    "type kill 0" "key ret" "wait 1" "type ps" "key ret" "wait 2" "shot /tmp/kill_2_killed.ppm" >/dev/null 2>&1
rm -f "$IMG"; echo "shots written: /tmp/kill_*.ppm"
