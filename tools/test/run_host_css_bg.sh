#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# CSS background colours checked on painted pixels (src/web/render.h on the host).
set -euo pipefail
cd "$(dirname "$0")"
export CPATH="$PWD/../../src:$PWD/../../generated/include:$PWD/../../include:$PWD/../.."   # the kernel headers include each other by their path under src/
gcc -O1 -g -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter -fsanitize=undefined,address -o /tmp/host_css_bg_test host_css_bg_test.c
/tmp/host_css_bg_test
