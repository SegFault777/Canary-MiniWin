#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# src/apps/shell_prompt.c (the text of MiniShell's user@pc:directory$ prompt, 1.1-alpha-15-r) on the real kernel code.
set -euo pipefail
cd "$(dirname "$0")"
export CPATH="$PWD/../../src:$PWD/../../generated/include:$PWD/../../include:$PWD/../.."
gcc -O1 -g -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter -fsanitize=undefined,address -o /tmp/host_prompt_test host_prompt_test.c
/tmp/host_prompt_test
