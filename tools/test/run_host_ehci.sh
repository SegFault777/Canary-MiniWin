#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The EHCI driver (src/drivers/bus/usb/ehci.c) against a FAKE EHCI controller that walks the asynchronous ring, runs qTDs, counts data toggles and
# follows short packets to the alternate pointer, plus a fake device that enforces the toggle. -m32 because the driver treats a pointer as a 32-bit
# bus address; ASan/UBSan on. Needs: gcc-multilib.   usage: tools/test/run_host_ehci.sh
set -euo pipefail
cd "$(dirname "$0")"
gcc -m32 -O1 -g -Wall -Wextra -Wno-unused-function -Wno-unused-parameter -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I../../src -I../../include -I../../generated/include -o /tmp/host_ehci_test host_ehci_test.c
/tmp/host_ehci_test
