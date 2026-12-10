#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# src/mm/heap/mm.h (page allocator + heap) on an ordinary array, with the address and undefined-behaviour sanitizers on. The page-frame bookkeeping is
# the Rust crate (src/mm/pmm), built here for the host as a static library (debug build: overflow checks on) and linked into the test.
set -euo pipefail
cd "$(dirname "$0")"
CARGO_TARGET_DIR=/tmp/mw_host_rust cargo build --offline --lib --quiet --manifest-path ../../Cargo.toml
export CPATH="$PWD/../../src:$PWD/../../generated/include:$PWD/../../include:$PWD/../.."   # the kernel headers include each other by their path under src/
gcc -O1 -g -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter -fsanitize=undefined,address -o /tmp/host_mm_test host_mm_test.c /tmp/mw_host_rust/debug/libmwrs.a
/tmp/host_mm_test
