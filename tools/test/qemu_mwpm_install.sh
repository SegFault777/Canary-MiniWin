#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# `mwpm install / remove` from end to end (1.1-alpha-15-ae), without the Internet. Builds a TEST kernel (-DMWPM_TEST_PORT: mwpm fetches by plain HTTP from the
# machine running QEMU), serves a small repository made from hello.mwp, and checks the volume with tools/mwfs.py after each boot:
#   1. update, install a package with a dependency  -> both in /progs, exactly the served bytes
#   2. boot the same disk again                     -> still there (an installed drive keeps it); removing the dependency is refused
#   3. a newer version in the list, upgrade         -> the new bytes
#   4. remove both                                  -> gone
#   5. a served file that differs from the index    -> refused, nothing written
#   6. the Live CD, restarted                       -> nothing is left, the hard disk untouched
# Afterwards build/ holds the TEST image: run ./build.sh again. Screenshots: /tmp/mwpmi_*.ppm.
set -uo pipefail
cd "$(dirname "$0")/../.."
PORT=8077
W=$(mktemp -d); IMG="$W/disk.img"
trap 'kill $SRV 2>/dev/null; rm -rf "$W"' EXIT
EXTRA_CFLAGS="-DMWPM_TEST_PORT=$PORT" ./build.sh >"$W/build.log" 2>&1 && tools/install_all.sh >>"$W/build.log" 2>&1 || { tail -20 "$W/build.log"; echo "FAIL  build"; exit 1; }
cp build/os-image.img "$IMG"
# repo VERSION-OF-GREET: greet (needs libg) and libg. Version 1.0.0 of greet is greeter.mwp, 1.1.0 is hello.mwp: different bytes, both real programs.
repo() {
    mkdir -p "$W/repo/dist/greet/1.0.0" "$W/repo/dist/greet/1.1.0" "$W/repo/dist/libg/1.0.0"
    cp build/greeter.mwp "$W/repo/dist/greet/1.0.0/GREET.MWP"; cp build/hello.mwp "$W/repo/dist/greet/1.1.0/GREET.MWP"; cp build/greeter.mwp "$W/repo/dist/libg/1.0.0/LIBG.MWP"
    mkdir -p "$W/repo/dist/libg/1.0.0/lib"; tools/build_slb.sh sdk/examples/slb/mathlib.c >/dev/null 2>&1; cp build/mathlib.slb "$W/repo/dist/libg/1.0.0/lib/mathlib.slb"
    head -c 66000 /dev/zero | tr '\0' 'm' > "$W/repo/dist/libg/1.0.0/blob.dat"
    python3 - "$W/repo" "$1" <<'PY'
import hashlib, json, sys
root, gv = sys.argv[1:3]
def entry(name, version, deps):
    path = "dist/%s/%s/%s.MWP" % (name, version, name.upper()); data = open(root + "/" + path, "rb").read()
    return {"name": name, "version": version, "title": name, "description": "test package", "author": "test", "license": "GPL-3.0-only",
            "file": name.upper() + ".MWP", "dependencies": deps, "path": path, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
libg = entry("libg", "1.0.0", [])
libg["files"] = [{"name": n, "size": len(d), "sha256": hashlib.sha256(d).hexdigest()} for n in ("lib/mathlib.slb", "blob.dat") for d in [open(root + "/dist/libg/1.0.0/" + n, "rb").read()]]
json.dump({"schema": 1, "packages": [entry("greet", gv, ["libg"]), libg]}, open(root + "/index.json", "w"), indent=1)
PY
}
repo 1.0.0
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

# same VERSION: /progs/greet/GREET.MWP on the disk is byte for byte that served version
same() { rm -f "$W/got.mwp"; python3 tools/mwfs.py get "$IMG" "$W/got.mwp" --lba "$LBA" --sectors "$SEC" --path /progs/greet/GREET.MWP >/dev/null 2>&1; cmp -s "$W/got.mwp" "$W/repo/dist/greet/$1/GREET.MWP"; }
# an extra file of libg on the disk is byte for byte the served one
extra() { rm -f "$W/got.bin"; python3 tools/mwfs.py get "$IMG" "$W/got.bin" --lba "$LBA" --sectors "$SEC" --path "/progs/libg/$1" >/dev/null 2>&1; cmp -s "$W/got.bin" "$W/repo/dist/libg/1.0.0/$1"; }
listed() { local out; out=$(have /progs); grep -qw "$1" <<<"$out"; }      # no pipe: with pipefail an early grep -q fails now and then

boot "${FIRST[@]}" "type mwpm update" "key ret" "wait 4" "type mwpm install greet" "key ret" "wait 8" "shot /tmp/mwpmi_1.ppm"
if same 1.0.0 && listed libg; then ok "install brings the dependency, byte for byte"; else bad "install with a dependency"; fi
if extra lib/mathlib.slb && extra blob.dat; then ok "the package's other files come with it, one of them over 60 KB"; else bad "extra files"; fi

boot "${LATER[@]}" "type mwpm remove libg" "key ret" "wait 3" "shot /tmp/mwpmi_2.ppm" "type run greet" "key ret" "wait 4" "shot /tmp/mwpmi_3.ppm"
if same 1.0.0; then ok "kept across a reboot"; else bad "kept across a reboot"; fi
if listed libg; then ok "a package another one needs is not removed"; else bad "libg was removed although greet needs it"; fi

repo 1.1.0
boot "${LATER[@]}" "type mwpm update" "key ret" "wait 4" "type mwpm upgrade" "key ret" "wait 6" "shot /tmp/mwpmi_4.ppm"
if same 1.1.0; then ok "upgrade replaces the program with the newer version"; else bad "upgrade"; fi

boot "${LATER[@]}" "type mwpm remove greet" "key ret" "wait 3" "type mwpm remove libg" "key ret" "wait 3" "shot /tmp/mwpmi_5.ppm"
if listed greet || listed libg; then bad "removed"; else ok "removed, the dependency afterwards"; fi

printf 'x' >> "$W/repo/dist/libg/1.0.0/LIBG.MWP"
boot "${LATER[@]}" "type mwpm install greet" "key ret" "wait 6"
if ! listed libg && ! listed greet && grep -aq "bad download" /tmp/serial_plain.log; then ok "a changed file is refused, and what needs it is not installed"; else bad "a changed file is refused"; fi

# the Live CD: nothing it installs survives, and the disk in the machine is not touched
repo 1.0.0
IMG="$W/blank.img"; truncate -s 16M "$IMG"; export QEMU_EXTRA="-cdrom build/os-image.iso -boot d"
boot "${FIRST[@]}" "type mwpm update" "key ret" "wait 4" "type mwpm install greet" "key ret" "wait 8" "shot /tmp/mwpmi_live.ppm"
grep -aq "\[LIVE\] running from RAM" /tmp/serial_plain.log && grep -aq "mwpm: installed. run greet" /tmp/serial_plain.log && ok "the Live CD installs" || bad "install on the Live CD"
boot "${FIRST[@]}" "type mwpm install greet" "key ret" "wait 4"
grep -aq "no list yet" /tmp/serial_plain.log || ! grep -aq "mwpm: installed" /tmp/serial_plain.log && ok "after a restart of the Live CD the package and the list are gone" || bad "the Live CD kept something"
boot "${FIRST[@]}" "type mwpm update" "key ret" "wait 4" "type mwpm install greet" "key ret" "wait 8"
grep -aq "mwpm: installed. run greet" /tmp/serial_plain.log && ok "... and greet installs as new" || bad "greet was not new after the restart"
if cmp -s "$IMG" <(head -c 16M /dev/zero); then ok "the hard disk was not written"; else bad "the Live CD wrote to the hard disk"; fi
exit $fail
