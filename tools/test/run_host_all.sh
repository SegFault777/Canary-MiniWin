#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Runs every tools/test/run_host_*.sh and prints one line each, then the number that failed. Needs the same tools as the single scripts
# (gcc, openssl, python3 + `cryptography`; run_host_ttf.sh wants the Liberation/DejaVu fonts). Takes a few minutes.
cd "$(dirname "$0")"
fail=0; n=0
for t in run_host_*.sh; do
    [ "$t" = run_host_all.sh ] && continue
    n=$((n+1))
    if timeout 600 bash "$t" > /tmp/${t%.sh}.log 2>&1; then echo "pass  $t"; else echo "FAIL  $t   (log: /tmp/${t%.sh}.log)"; fail=$((fail+1)); fi
done
echo "$((n-fail))/$n host test scripts passed"
[ $fail -eq 0 ]
