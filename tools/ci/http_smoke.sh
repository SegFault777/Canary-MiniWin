#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# MiniWeb against tools/test/webserver.py in QEMU: an ordinary chunked page, and the two hostile chunk-size responses of issue #1 (the kernel must finish the page, not freeze).
# Exit status 0 only if all three end with `RESULT http-ok`.
cd "$(dirname "$0")/../.."
fail=0
for page in chunked evil1 evil2; do
    out=$(bash tools/test/qemu_plain_http.sh 40 "/$page" 2>&1)
    echo "$out" | grep -a "AUTOTEST\] \(RESULT\|status\)" | sed "s/^/[$page] /"
    echo "$out" | grep -aq "RESULT http-ok" && echo "ok    $page" || { echo "FAIL  $page"; fail=1; }
done
exit $fail
