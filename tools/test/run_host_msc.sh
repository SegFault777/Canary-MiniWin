#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The USB mass storage class driver (src/drivers/bus/usb/msc.c) against a fake Bulk-Only device, on the build host, with ASan/UBSan.
# Needs: gcc.   usage: tools/test/run_host_msc.sh
set -euo pipefail
cd "$(dirname "$0")"
gcc -O1 -g -Wall -Wextra -Wno-unused-function -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I../../src -I../../include -I../../generated/include -o /tmp/host_msc_test host_msc_test.c
/tmp/host_msc_test
