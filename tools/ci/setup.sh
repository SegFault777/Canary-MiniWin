#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Installs everything needed to build MiniWin and run every test (the host suites, the QEMU tests) on a fresh Ubuntu 24.04: a GitHub Actions runner, or a clean VM / container.
#   tools/ci/setup.sh
set -euo pipefail
SUDO=""; [ "$(id -u)" -ne 0 ] && SUDO="sudo"
$SUDO apt-get update -qq
$SUDO env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    nasm qemu-system-x86 gcc-multilib python3 python3-pil python3-pip xorriso rsync zip unzip openssl git ca-certificates curl \
    rustc cargo rust-src libclang-dev clang python3-clang fonts-liberation fonts-dejavu-core \
    cmake lld mtools ovmf qemu-efi-aarch64 qemu-system-arm gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu
$SUDO python3 -m pip install --break-system-packages --quiet fonttools cryptography libclang
# The QEMU tests run tools/test/webserver.py on port 80 of the host (the guest sees it as 10.0.2.2:80)
$SUDO sysctl -qw net.ipv4.ip_unprivileged_port_start=0 || true
echo "tools ready: $(nasm -v | head -1); $(qemu-system-i386 --version | head -1); $(rustc --version)"
