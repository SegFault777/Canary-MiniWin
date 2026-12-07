#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The UHCI driver (src/drivers/bus/usb/uhci.c) against a FAKE UHCI controller (I/O-port registers, the frame list, queue heads, TDs as single transactions, the
# SPD short-packet stop, a low-speed bit that must match the device) plus a fake device that enforces the data toggle.
# -m32 because the driver treats a pointer as a 32-bit bus address; ASan/UBSan on. Needs: gcc-multilib.   usage: tools/test/run_host_uhci.sh
set -euo pipefail
cd "$(dirname "$0")"
gcc -m32 -O1 -g -Wall -Wextra -Wno-unused-function -Wno-unused-parameter -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I../../src -I../../include -I../../generated/include -o /tmp/host_uhci_test host_uhci_test.c
/tmp/host_uhci_test
