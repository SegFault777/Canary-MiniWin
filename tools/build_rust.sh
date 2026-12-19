#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# build_rust.sh OUT.a -- builds MiniWin's Rust half (Cargo.toml, src/lib.rs) as a 32-bit freestanding static library.
#
# The crate is `no_std` and has no allocator, so only `core` is needed, but there is no prebuilt `core` for MiniWin's own target
# (config/arch/i686-miniwin.json), so cargo builds it from the toolchain's rust-src (-Z build-std=core). That is an unstable cargo flag; a
# stable toolchain accepts it with RUSTC_BOOTSTRAP=1. What you need: `cargo`, `rustc` >= 1.75 and the `rust-src` component
#   Debian/Ubuntu:  apt install rustc cargo rust-src
#   rustup:         rustup toolchain install nightly --component rust-src      (then `rustup default nightly`, or RUSTUP_TOOLCHAIN=nightly)
# The Debian rust-src has no Cargo.lock for the standard library workspace (cargo needs one); this script makes a small copy of it in
# $BUILD/rust-src with a lock file generated once (needs network access to crates.io the first time).
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=${1:?usage: build_rust.sh OUT.a}
TARGET=${MW_RUST_TARGET:-i686-miniwin}          # 1.1-alpha-15-w: x86_64-miniwin for the 64-bit kernel (config/arch/<target>.json)
BUILD=${BUILD:-build}
mkdir -p "$BUILD"
. tools/rust_path.sh                      # finds a rustup-installed cargo that is not on this shell's PATH
command -v cargo >/dev/null 2>&1 || { echo "ERROR: cargo not found. Install it: sudo apt install rustc cargo rust-src  (or rustup, see tools/build_rust.sh; tools/check_tools.sh lists everything the build needs)" >&2; exit 1; }
export RUSTC_BOOTSTRAP=1
SYSROOT=$(rustc --print sysroot)
SRC=$SYSROOT/lib/rustlib/src/rust
[ -d "$SRC/library/core" ] || SRC=$(readlink -f "$SRC" 2>/dev/null || echo "$SRC")
[ -d "$SRC/library/core" ] || { echo "ERROR: rust-src not found under $SYSROOT (apt install rust-src, or rustup component add rust-src)" >&2; exit 1; }
if [ ! -f "$SRC/Cargo.lock" ]; then
    COPY=$(cd "$BUILD" && pwd)/rust-src
    if [ ! -f "$COPY/Cargo.lock" ]; then
        echo "  (preparing a copy of the Rust standard library sources with a lock file: $COPY)"
        rm -rf "$COPY"; mkdir -p "$COPY"
        cp -r "$SRC/library" "$COPY/library"
        cat > "$COPY/Cargo.toml" <<'TOML'
[workspace]
resolver = "1"
members = ["library/std", "library/sysroot"]
exclude = ["library/backtrace", "library/portable-simd", "library/stdarch"]

[profile.release.package.compiler_builtins]
debug-assertions = false
overflow-checks = false
codegen-units = 10000

[patch.crates-io]
rustc-std-workspace-core = { path = 'library/rustc-std-workspace-core' }
rustc-std-workspace-alloc = { path = 'library/rustc-std-workspace-alloc' }
rustc-std-workspace-std = { path = 'library/rustc-std-workspace-std' }
TOML
        (cd "$COPY" && cargo generate-lockfile >/dev/null 2>&1) || { echo "ERROR: could not generate the lock file for the standard library (is crates.io reachable?)" >&2; exit 1; }
    fi
    export __CARGO_TESTS_ONLY_SRC_ROOT=$COPY
fi
export CARGO_TARGET_DIR=$(cd "$BUILD" && pwd)/rust-target
cargo build --release -Z build-std=core -Z build-std-features=compiler-builtins-mem \
    --target config/arch/$TARGET.json 2>&1 | grep -v "^\s*\(Compiling\|Downloaded\|Downloading\|Updating\|Locking\|Adding\|Fresh\)" || true
LIB=$CARGO_TARGET_DIR/$TARGET/release/libmwrs.a
[ -f "$LIB" ] || { echo "ERROR: the Rust build did not produce $LIB" >&2; exit 1; }
cp "$LIB" "$OUT"
echo "  Rust half: $(stat -c%s "$OUT") bytes ($OUT)"
