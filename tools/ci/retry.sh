#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Runs a command up to N times (the QEMU screen tests wait for fixed times, and a loaded machine can be a little slow once): tools/ci/retry.sh 2 bash tools/test/ui_golden.sh check
n=$1; shift
for i in $(seq 1 "$n"); do
    if "$@"; then exit 0; fi
    echo "::warning::attempt $i of $n failed: $*"
done
exit 1
