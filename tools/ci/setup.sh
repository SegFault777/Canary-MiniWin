#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Installs everything needed to build MiniWin and run every test (the host suites, the QEMU tests) on a fresh Ubuntu 24.04: a GitHub Actions runner, or a clean VM / container.
#   tools/ci/setup.sh
set -euo pipefail
SUDO=""; [ "$(id -u)" -ne 0 ] && SUDO="sudo"

# Nothing here may hang for ever (1.1-alpha-15-ac.1: a CI job sat in this script until its 30 minute limit, twice). Every download step has a time limit, is
# tried again, and says on the run's page how long it took, so a stuck one can be named without the log.
APT_OPTS=(-o Acquire::Retries=3 -o Acquire::http::Timeout=30 -o Acquire::https::Timeout=30 -o DPkg::Lock::Timeout=120)
step() {   # step LIMIT_SECONDS "what" command...
    local limit=$1 what=$2 try start; shift 2
    for try in 1 2 3; do
        start=$SECONDS
        if timeout -k 20 "$limit" "$@" </dev/null; then
            if [ -n "${CI:-}" ]; then echo "::notice::setup: $what took $((SECONDS - start)) s (try $try)"; fi
            return 0
        fi
        echo "::warning::setup: $what failed or ran over $limit s (try $try of 3, after $((SECONDS - start)) s)"
        if [ -n "${CI:-}" ]; then                                          # a runner's nearby mirror is sometimes very slow: try the main archive
            $SUDO sed -i 's|azure\.archive\.ubuntu\.com|archive.ubuntu.com|g' /etc/apt/sources.list /etc/apt/sources.list.d/* /etc/apt/apt-mirrors.txt 2>/dev/null || true
        fi
        $SUDO env DEBIAN_FRONTEND=noninteractive timeout -k 20 180 dpkg --configure -a </dev/null || true     # an install that was cut off
    done
    echo "::error::setup: $what did not succeed in 3 tries"; return 1
}
apt_get() { local limit=$1 what=$2; shift 2; step "$limit" "$what" $SUDO env DEBIAN_FRONTEND=noninteractive NEEDRESTART_MODE=l apt-get "${APT_OPTS[@]}" "$@"; }
# on a hosted runner: do not rebuild the manual page index after every install (nobody reads it there, and it can take minutes)
if [ -n "${CI:-}" ]; then echo "man-db man-db/auto-update boolean false" | $SUDO debconf-set-selections || true; $SUDO rm -f /var/lib/man-db/auto-update || true; fi

apt_get 180 "apt-get update" update -qq
apt_get 240 "the packages" install -y --no-install-recommends \
    nasm qemu-system-x86 gcc libc6-dev-i386 python3 python3-pil python3-pip xorriso rsync zip unzip openssl git ca-certificates curl \
    rustc cargo rust-src libclang-dev clang python3-clang fonts-liberation fonts-dejavu-core \
    cmake lld mtools ovmf qemu-efi-aarch64 qemu-system-arm gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu
# NOT the "gcc-multilib" package: Ubuntu makes it conflict with every cross compiler, so installing the AArch64 one removes it and the 32-bit build stops working. The versioned package of the same
# gcc does not conflict; the one thing it lacks is the /usr/include/asm link the 32-bit host tests need.
apt_get 240 "the 32-bit compiler libraries" install -y --no-install-recommends "gcc-$(gcc -dumpversion | cut -d. -f1)-multilib"
[ -e /usr/include/asm ] || $SUDO ln -s x86_64-linux-gnu/asm /usr/include/asm
step 240 "pip" $SUDO python3 -m pip install --timeout 30 --retries 3 --break-system-packages --quiet fonttools cryptography libclang
# The QEMU tests run tools/test/webserver.py on port 80 of the host (the guest sees it as 10.0.2.2:80)
$SUDO sysctl -qw net.ipv4.ip_unprivileged_port_start=0 || true
echo "tools ready: $(nasm -v | head -1); $(qemu-system-i386 --version | head -1); $(rustc --version)"
