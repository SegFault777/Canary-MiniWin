#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The OHCI driver (src/drivers/bus/usb/ohci.c) against a FAKE OHCI controller that walks the control and bulk lists, skips and halts EDs, runs TDs (explicit
# toggles, buffer rounding, the two-page buffer rule, three error tries, the done queue) plus a fake device that enforces the data toggle.
# -m32 because the driver treats a pointer as a 32-bit bus address; ASan/UBSan on. Needs: gcc-multilib.   usage: tools/test/run_host_ohci.sh
set -euo pipefail
cd "$(dirname "$0")"
gcc -m32 -O1 -g -Wall -Wextra -Wno-unused-function -Wno-unused-parameter -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I../../src -I../../include -I../../generated/include -o /tmp/host_ohci_test host_ohci_test.c
/tmp/host_ohci_test
