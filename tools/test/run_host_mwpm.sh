#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The package index reader of mwpm (src/apps/mwpm_index.c): good, broken, truncated and random input, with AddressSanitizer and UBSan.
set -e
cd "$(dirname "$0")/../.."
T=$(mktemp -d) && trap 'rm -rf "$T"' EXIT
gcc -std=gnu11 -g -O1 -Wall -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -Iinclude -o "$T/t" tools/test/host_mwpm_test.c src/apps/mwpm_index.c
"$T/t"
