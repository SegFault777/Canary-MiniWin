#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/rust_target.py must work for an ordinary user. Root can write anywhere, so a probe that writes to /dev looks fine until somebody else builds (1.1-alpha-15-y.1):
# when this runs as root it drops to "nobody". The copy it runs lives in a directory with a space and parentheses in its name, like a downloaded "name (1)" folder.
cd "$(dirname "$0")/../.."
command -v rustc >/dev/null || . tools/rust_path.sh
command -v rustc >/dev/null || { echo "FAIL: no rustc"; exit 1; }
T=$(mktemp -d) && trap 'rm -rf "$T"' EXIT
D="$T/MiniWin (1)"
mkdir -p "$D/out" "$D/home" && cp tools/rust_target.py config/arch/*-miniwin.json "$D/"
run=()
if [ "$(id -u)" = 0 ]; then
    chmod 755 "$T" "$D" && chmod 644 "$D"/*.py "$D"/*.json && chmod 777 "$D/out" "$D/home"
    if ! command -v runuser >/dev/null || ! runuser -u nobody -- env "PATH=$PATH" "HOME=$D/home" rustc --version >/dev/null 2>&1; then
        echo "skipped: running as root, and 'nobody' cannot run this rustc"; exit 0
    fi
    run=(runuser -u nobody --)
fi
fail=0; n=0
for spec in "$D"/*-miniwin.json; do
    name=$(basename "$spec"); n=$((n+1))
    if (cd "$D/out" && "${run[@]}" env "PATH=$PATH" "HOME=$D/home" "TMPDIR=$D/out" "RUSTUP_HOME=${RUSTUP_HOME:-$HOME/.rustup}" python3 "$D/rust_target.py" "$spec" "$D/out/$name"); then
        echo "  ok    $name"
    else
        echo "  FAIL  $name"; fail=$((fail+1))
    fi
done
echo "rust target specs as an ordinary user: $((n-fail))/$n"
[ $n -gt 0 ] && [ $fail -eq 0 ]
