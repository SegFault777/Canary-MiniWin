#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# mm_zero() / mm_copy() (src/mm/heap/mm.h): the target's rep stosl / rep movsl code, compiled as 32-bit so that it is the code the kernel runs.
set -euo pipefail
cd "$(dirname "$0")"
export CPATH="$PWD/../../src:$PWD/../../generated/include:$PWD/../../include:$PWD/../.."
gcc -m32 -O1 -g -Wall -Wextra -Wno-unused-function -fsanitize=undefined -o /tmp/host_memfill_test host_memfill_test.c
/tmp/host_memfill_test
