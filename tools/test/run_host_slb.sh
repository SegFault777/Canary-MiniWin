#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The shared-library format: tools/build_slb.sh + tools/mkslb.py, loaded and called by sdk/include/mw_slb.h as 32-bit code.
set -euo pipefail
cd "$(dirname "$0")/../.."
tools/build_slb.sh sdk/examples/slb/mathlib.c
gcc -m32 -O1 -Wall -Wextra -Isdk/include -o /tmp/host_slb_test tools/test/host_slb_test.c
/tmp/host_slb_test build/mathlib.slb
