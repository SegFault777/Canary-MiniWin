#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# `mwpm install / remove` from end to end (1.1-alpha-15-ae), without the Internet. Builds a TEST kernel (-DMWPM_TEST_PORT: mwpm fetches by plain HTTP from the
# machine running QEMU), serves a small repository made from hello.mwp, and checks the volume with tools/mwfs.py after each boot:
#   1. update, install, run                       -> /progs/<pkg>/ holds exactly the served bytes
#   2. boot the same disk again, run               -> still there (an installed drive keeps it)
#   3. remove                                      -> gone
#   4. a served file that differs from the index   -> refused, nothing written
# Afterwards build/ holds the TEST image: run ./build.sh again. Screenshots: /tmp/mwpmi_*.ppm.
set -uo pipefail
cd "$(dirname "$0")/../.."
PORT=8077
W=$(mktemp -d); IMG="$W/disk.img"
trap 'kill $SRV 2>/dev/null; rm -rf "$W"' EXIT
EXTRA_CFLAGS="-DMWPM_TEST_PORT=$PORT" ./build.sh >"$W/build.log" 2>&1 && tools/install_all.sh >>"$W/build.log" 2>&1 || { tail -20 "$W/build.log"; echo "FAIL  build"; exit 1; }
cp build/os-image.img "$IMG"
mkdir -p "$W/repo/dist/greet/1.0.0"
cp build/greeter.mwp "$W/repo/dist/greet/1.0.0/GREET.MWP"
python3 - "$W/repo" <<'PY'
import hashlib, json, sys
root = sys.argv[1]; data = open(root + "/dist/greet/1.0.0/GREET.MWP", "rb").read()
json.dump({"schema": 1, "packages": [{"name": "greet", "version": "1.0.0", "title": "Greet", "description": "test package", "author": "test", "license": "GPL-3.0-only",
    "file": "GREET.MWP", "path": "dist/greet/1.0.0/GREET.MWP", "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}]}, open(root + "/index.json", "w"), indent=1)
PY
(cd "$W/repo" && exec python3 -m http.server $PORT >"$W/http.log" 2>&1) & SRV=$!
LBA=$(grep -oP 'MW_ROOTFS_LBA\s+\K\d+' src/fs/mwfs/fs.h); SEC=$(grep -oP 'MW_ROOTFS_STOCK_SECTORS\s+\K\d+' src/fs/mwfs/fs.h)
fail=0
ok()   { echo "ok    $1"; }
bad()  { echo "FAIL  $1"; fail=1; }
have() { python3 tools/mwfs.py ls "$IMG" --lba "$LBA" --sectors "$SEC" --path "$1" 2>/dev/null; }
# boot, open MiniShell, become root (first boot: choose the password; later: log in), then the given steps
FIRST=("type mwtestpw" "key ret" "wait 1" "type mwtestpw" "key ret" "wait 2")
LATER=("type root" "key ret" "wait 1" "type mwtestpw" "key ret" "wait 2")
boot() { IMG="$IMG" tools/test/qemu_plain.sh "wait 26" "move 50 202" "click" "click" "wait 4" "move 300 307" "click" "$@" >/dev/null 2>&1; grep -a "\[MWPM\]" /tmp/serial_plain.log | tr -d '\r'; }

boot "${FIRST[@]}" "type mwpm update" "key ret" "wait 4" "type mwpm install greet" "key ret" "wait 5" "shot /tmp/mwpmi_1.ppm" "type run greet" "key ret" "wait 4" "shot /tmp/mwpmi_2.ppm"
python3 tools/mwfs.py get "$IMG" "$W/got.mwp" --lba "$LBA" --sectors "$SEC" --path /progs/greet/GREET.MWP >/dev/null 2>&1
if cmp -s "$W/got.mwp" "$W/repo/dist/greet/1.0.0/GREET.MWP"; then ok "installed, byte for byte"; else bad "installed, byte for byte"; fi

boot "${LATER[@]}" "type run greet" "key ret" "wait 4" "shot /tmp/mwpmi_3.ppm"
if have /progs/greet | grep -q GREET.MWP; then ok "kept across a reboot"; else bad "kept across a reboot"; fi

boot "${LATER[@]}" "type mwpm remove greet" "key ret" "wait 3" "shot /tmp/mwpmi_4.ppm"
if have /progs | grep -qw greet; then bad "removed"; else ok "removed"; fi

printf 'x' >> "$W/repo/dist/greet/1.0.0/GREET.MWP"
boot "${LATER[@]}" "type mwpm install greet" "key ret" "wait 5" "shot /tmp/mwpmi_5.ppm"
if ! have /progs | grep -qw greet && grep -aq "bad download" /tmp/serial_plain.log; then ok "a changed file is refused"; else bad "a changed file is refused"; fi
exit $fail
