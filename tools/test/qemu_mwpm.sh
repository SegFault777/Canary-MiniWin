#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# `mwpm update / search / info / install` in MiniShell against the REAL package repository on GitHub (needs the Internet; not part of CI for that reason).
# Screenshots: /tmp/mwpm_{1,2}.ppm; the serial log must say the index was saved.
#   usage: tools/test/qemu_mwpm.sh [image]
set -uo pipefail
cd "$(dirname "$0")/../.."
SRC=${1:-build/os-image.img}; IMG=/tmp/mwpm_$$.img; cp "$SRC" "$IMG"
# the guest needs TODAY's date: certificates are checked against its clock, and the screen tests' fixed date is older than the server's certificate
QEMU_RTC="base=utc" IMG="$IMG" tools/test/qemu_plain.sh "wait 26" "move 50 202" "click" "click" "wait 4" "move 300 307" "click" "type mwtestpw" "key ret" "wait 1" "type mwtestpw" "key ret" "wait 2" \
    "type mwpm search" "key ret" "wait 2" "type mwpm update" "key ret" "wait 20" "shot /tmp/mwpm_1.ppm" "type mwpm search hello" "key ret" "wait 2" "type mwpm info hello" "key ret" "wait 3" "shot /tmp/mwpm_2.ppm" "type mwpm install hello" "key ret" "wait 20" "type run hello" "key ret" "wait 4" "shot /tmp/mwpm_3.ppm" "move 110 471" "click" "wait 1" "move 200 300" "click" "type mwpm install text-editor-plus" "key ret" "wait 25" "type run text-editor-plus" "key ret" "wait 5" "shot /tmp/mwpm_4.ppm" >/dev/null 2>&1
rm -f "$IMG"
grep -a "\[MWPM\]" /tmp/serial_plain.log | tr -d '\r'
if grep -aq "\[MWPM\] mwpm: updated, " /tmp/serial_plain.log; then echo "ok    mwpm update"; else echo "FAIL  mwpm update: $(grep -a -E "\[(MWPM|HTTPS|DNS)\]" /tmp/serial_plain.log | tr -d '\r' | tail -3 | tr '\n' ' ')"; exit 1; fi
if grep -aq "\[MWPM\] mwpm: installed" /tmp/serial_plain.log; then echo "ok    mwpm install hello"; else echo "FAIL  mwpm install: $(grep -a "\[MWPM\]" /tmp/serial_plain.log | tail -1 | tr -d '\r')"; exit 1; fi
if grep -aq "\[MWPM\] mwpm: installed. run text-editor-plus" /tmp/serial_plain.log; then echo "ok    mwpm install text-editor-plus"; else echo "FAIL  mwpm install text-editor-plus: $(grep -a "\[MWPM\]" /tmp/serial_plain.log | tail -1 | tr -d '\r')"; exit 1; fi
