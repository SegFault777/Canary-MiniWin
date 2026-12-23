#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Runs a command up to N times (the QEMU screen tests wait for fixed times, and a loaded machine can be a little slow once): tools/ci/retry.sh 2 bash tools/test/ui_golden.sh check
# What went wrong is repeated as GitHub annotations (::warning:: / ::error::), so it can be read on the run's page without opening the log. N=1 just adds the annotations.
n=$1; shift
log=$(mktemp) && trap 'rm -f "$log"' EXIT
for i in $(seq 1 "$n"); do
    "$@" 2>&1 | tee "$log"
    if [ "${PIPESTATUS[0]}" = 0 ]; then exit 0; fi
    echo "::warning::attempt $i of $n failed: $*"
done
# annotations are one line each and GitHub keeps ten per step: the lines that name a failure, else the end of the output
msg=$(grep -aiE '^(FAIL|error)|error:|over budget|too big|FAILED' "$log" | tail -8)
[ -n "$msg" ] || msg=$(tail -8 "$log")
printf '%s\n' "$msg" | while IFS= read -r line; do echo "::error::${line//%/%25}"; done
exit 1
