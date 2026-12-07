#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The USB HID keyboard code (src/drivers/bus/usb/hid.c): presses, releases, rollover and key repeat against the clock the kernel really uses
# (since the PIT became the 1 kHz tick: mw_irq_ticks). ASan/UBSan on, -m32 like the other USB tests. Needs: gcc-multilib.   usage: tools/test/run_host_hid.sh
set -euo pipefail
cd "$(dirname "$0")"
gcc -m32 -O1 -g -Wall -Wextra -Wno-unused-function -Wno-sign-compare -Wno-unused-parameter -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I../../src -I../../include -I../../generated/include -o /tmp/host_hid_test host_hid_test.c
/tmp/host_hid_test
