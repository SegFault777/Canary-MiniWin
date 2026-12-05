#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The Rust half on the build host: its unit tests (the scheduler policy, the bitmap) and the check that include/kernel/rust.h, the Rust
# sources and the C definitions agree (the check itself is tested on deliberately broken copies). Needs cargo + rustc (apt install rustc cargo).
set -euo pipefail
cd "$(dirname "$0")/../.."
cargo test --offline --lib 2>&1 | grep -E "^test result|FAILED|error" 
python3 tools/test/check_rust_abi.py
python3 tools/test/check_rust_abi.py --self-test | tail -1
