#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# How many copies of a program can run (1.1-alpha-15-p): builds a single-instance variant of sdk/examples/spin.c (`@mwp instances: single`), installs it as
# ONCE.MWP into a COPY of the image, boots it and starts ONCE twice and the stock SPIN (no flag: as many as there are free program windows) twice from MiniShell.
# Expected: the second ONCE is refused with a sentence and brings the first one's window to the front; both SPINs run; `ps` lists three programs.
#   usage: tools/test/qemu_instances.sh [image]      shots: /tmp/instances_1_second_once.ppm  /tmp/instances_2_ps.ppm
set -uo pipefail
cd "$(dirname "$0")/../.."
SRC=${1:-build/os-image.img}; IMG=/tmp/instances_$$.img; cp "$SRC" "$IMG"
TMP=sdk/examples/zz_once.c
{ echo '/* @mwp instances: single */'; sed 's|@mwp title:.*|@mwp title: Once */|' sdk/examples/spin.c; } > "$TMP"
sdk/build.sh "$TMP" >/dev/null 2>&1; sdk/install.sh "$TMP" ONCE.MWP "$IMG" >/dev/null 2>&1; rc=$?; rm -f "$TMP" build/zz_once.*
[ $rc -eq 0 ] || { echo "could not build or install ONCE.MWP"; exit 1; }
IMG="$IMG" tools/test/qemu_plain.sh "wait 26" "move 50 202" "click" "click" "wait 4" "move 300 307" "click" "type mwtestpw" "key ret" "wait 1" "type mwtestpw" "key ret" "wait 2" \
    "type run once.mwp" "key ret" "wait 4" "move 110 471" "click" "wait 1" "move 300 307" "click" \
    "type run once.mwp" "key ret" "wait 3" "shot /tmp/instances_1_second_once.ppm" \
    "move 110 471" "click" "wait 1" "move 300 307" "click" "type run spin.mwp" "key ret" "wait 4" "move 110 471" "click" "wait 1" "move 300 307" "click" \
    "type run spin.mwp" "key ret" "wait 4" "move 110 471" "click" "wait 1" "move 300 307" "click" \
    "type ps" "key ret" "wait 2" "shot /tmp/instances_2_ps.ppm" >/dev/null 2>&1
rm -f "$IMG"; echo "shots written: /tmp/instances_1_second_once.ppm /tmp/instances_2_ps.ppm"
