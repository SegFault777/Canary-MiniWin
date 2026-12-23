#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# check_tools.sh -- the build's pre-flight check (1.1-alpha-15-w.2): looks for every tool ./build.sh and tools/install_all.sh need BEFORE the first step runs, and reports ALL that are missing at once
# with the one command that installs them, instead of letting the build die at the first (nasm in step 1, a 32-bit gcc in step 3, cargo in step 3b, ...). Exit status 0 = everything is there.
# The packages are Debian/Ubuntu names (also what WSL gives you). Not checked here: what only the tests need (QEMU, xorriso, cryptography, ...); tools/ci/setup.sh installs those too.
WHAT=("$@")                       # (kept: the version parsing below uses `set --`)
cd "$(dirname "$0")/.."
# shellcheck source=tools/rust_path.sh
. tools/rust_path.sh
pkgs=(); notes=()
add() { local p; for p in "${pkgs[@]:-}"; do [ "$p" = "$1" ] && return; done; pkgs+=("$1"); }
need_cmd() { command -v "$1" >/dev/null 2>&1 || { notes+=("$1 is not installed ($2)"); add "$3"; return 1; }; }

need_cmd nasm "assembles the boot loader and the kernel entry" nasm
need_cmd python3 "generates headers, packs the kernel, builds the disk image" python3
need_cmd gcc "compiles the kernel" gcc
need_cmd ld "links the kernel" binutils
need_cmd objcopy "makes the flat binaries" binutils
need_cmd xorriso "makes the live ISO (tools/install_all.sh)" xorriso
if command -v gcc >/dev/null 2>&1; then
    echo 'int main(void) { return 0; }' | gcc -m32 -ffreestanding -nostdlib -fno-pie -x c - -c -o /dev/null 2>/dev/null || { notes+=("gcc cannot build 32-bit code (the 32-bit headers and libraries are missing)"); if command -v aarch64-linux-gnu-gcc >/dev/null 2>&1; then add "gcc-$(gcc -dumpversion | cut -d. -f1)-multilib"; else add gcc-multilib; fi; }
fi
if command -v ld >/dev/null 2>&1; then
    ld -V 2>/dev/null | grep -q elf_i386 || { notes+=("ld has no 32-bit x86 (elf_i386) emulation"); add binutils; }
fi
if command -v python3 >/dev/null 2>&1; then
    python3 -c 'import PIL' 2>/dev/null || { notes+=("the Python module PIL (Pillow) is missing: icons and the splash are converted with it"); add python3-pil; }
fi
if need_cmd cargo "builds the Rust half of the kernel" cargo; then
    :
fi
if need_cmd rustc "builds the Rust half of the kernel" rustc; then
    v=$(rustc --version 2>/dev/null | sed -E 's/^rustc ([0-9]+)\.([0-9]+).*/\1 \2/')
    set -- $v
    if [ -n "${1:-}" ] && { [ "$1" -lt 1 ] || { [ "$1" -eq 1 ] && [ "${2:-0}" -lt 75 ]; }; }; then notes+=("rustc is too old: $(rustc --version) (1.75 or newer is needed)"); add rustc; fi
    sysroot=$(rustc --print sysroot 2>/dev/null)
    src=$sysroot/lib/rustlib/src/rust
    [ -d "$src/library/core" ] || src=$(readlink -f "$src" 2>/dev/null || echo "$src")
    [ -d "$src/library/core" ] || { notes+=("the Rust standard library sources (rust-src) are missing: cargo builds 'core' for MiniWin's own target from them"); add rust-src; }
fi

# What the UEFI builds add (1.1-alpha-15-w/x): `check_tools.sh uefi` for tools/build_x86_64.sh, `check_tools.sh aarch64` for tools/build_aarch64.sh (which implies uefi): the loader is made by clang + lld-link,
# the disk by mtools (a FAT system partition without root), the AArch64 kernel by a cross compiler.
for what in "${WHAT[@]:-}"; do
    case "$what" in
        uefi|aarch64)
            need_cmd clang "compiles the UEFI loader" clang
            need_cmd lld-link "links the UEFI loader (a PE image)" lld
            need_cmd mformat "makes the FAT system partition of the UEFI disk" mtools
            need_cmd mcopy "copies the loader and the kernel into it" mtools
            need_cmd mmd "makes its directories" mtools;;
    esac
    if [ "$what" = aarch64 ]; then
        if ! need_cmd aarch64-linux-gnu-gcc "compiles the AArch64 kernel (a cross compiler)" gcc-aarch64-linux-gnu && dpkg -s gcc-multilib >/dev/null 2>&1; then
            add "gcc-$(gcc -dumpversion | cut -d. -f1)-multilib"    # apt removes gcc-multilib for the cross compiler: this one stays
        fi
        need_cmd aarch64-linux-gnu-ld "links it" binutils-aarch64-linux-gnu
        need_cmd aarch64-linux-gnu-objcopy "makes the flat binary" binutils-aarch64-linux-gnu
    fi
done

if [ ${#notes[@]} -eq 0 ]; then exit 0; fi
echo "ERROR: the build cannot run yet. What is missing:" >&2
for n in "${notes[@]}"; do echo "  - $n" >&2; done
echo "" >&2
echo "On Debian, Ubuntu or WSL, one command installs all of it:" >&2
echo "    sudo apt update && sudo apt install ${pkgs[*]}" >&2
case " ${pkgs[*]} " in *" cargo "*|*" rustc "*|*" rust-src "*)
    echo "" >&2
    echo "(Rust from rustup works too: rustup toolchain install nightly --component rust-src, then rustup default nightly." >&2
    echo " If rustup is already installed and this still fails, open a new terminal or run: . \$HOME/.cargo/env)" >&2;;
esac
echo "Everything the tests need as well (QEMU, xorriso, ...): sudo tools/ci/setup.sh" >&2
exit 1
