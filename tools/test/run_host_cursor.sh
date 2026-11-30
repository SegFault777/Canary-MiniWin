#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The pointer trails of src/ui/cursor.h with a fake clock and a canvas (ASan/UBSan).
#   tools/test/run_host_cursor.sh
set -euo pipefail
cd "$(dirname "$0")"
export CPATH="$PWD/../../src:$PWD/../../generated/include:$PWD/../../include:$PWD/../.."   # the kernel headers include each other by their path under src/
gcc -O1 -g -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-comment -fsanitize=address,undefined -fno-sanitize-recover=undefined -o /tmp/host_cursor_test host_cursor_test.c
/tmp/host_cursor_test
