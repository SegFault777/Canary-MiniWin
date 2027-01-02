#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# .mwpkg packages: tools/mwsetup.py makes one, sdk/include/mw_pkg.h reads it; bad scripts are refused.
set -euo pipefail
cd "$(dirname "$0")/../.."
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
printf 'MZ-not-a-real-program' > "$W/app.bin"; printf 'hello\n' > "$W/data.txt"
cat > "$W/t.iss" <<'ISS'
[Setup]
AppName=Host Test
DefaultDirName=hosttest
[Files]
Source: "app.bin"; DestDir: "{app}"; DestName: "APP.mwp"
Source: "data.txt"; DestDir: "{app}\lib"
ISS
python3 tools/mwsetup.py "$W/t.iss" -o "$W"
gcc -O1 -Wall -Wextra -Isdk/include -o "$W/t" tools/test/host_mwpkg_test.c
"$W/t" "$W/hosttest-setup.mwpkg"
refused() { if python3 tools/mwsetup.py "$W/b.iss" -o "$W" >/dev/null 2>&1; then echo "FAIL: accepted $1"; exit 1; fi; }
sed 's/DefaultDirName=hosttest/DefaultDirName=notepad/' "$W/t.iss" > "$W/b.iss"; refused "an app's name as folder"
sed 's/DestDir: "{app}\\lib"/DestDir: "{app}\\..\\x"/' "$W/t.iss" > "$W/b.iss"; refused "a destination outside the folder"
sed 's/DestName: "APP.mwp"/DestName: "APP.bin"/' "$W/t.iss" > "$W/b.iss"; refused "a package without a program"
echo "host_mwpkg: bad scripts refused"
