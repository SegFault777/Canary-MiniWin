# SPDX-License-Identifier: GPL-3.0-only
# rust_path.sh -- sourced by tools/build_rust.sh and tools/check_tools.sh (1.1-alpha-15-w.2).
# rustup installs cargo and rustc under ~/.cargo/bin and only an interactive shell's profile puts that on PATH: a build started from a script, an IDE or `sudo -u` does not see it. Look in the places
# the usual installers use and put the first one that has a cargo on PATH, unless a cargo is already found.
if ! command -v cargo >/dev/null 2>&1; then
    for d in "${CARGO_HOME:-$HOME/.cargo}/bin" "$HOME/.cargo/bin" /usr/local/cargo/bin /opt/cargo/bin; do
        if [ -x "$d/cargo" ]; then PATH="$d:$PATH"; export PATH; break; fi
    done
fi
