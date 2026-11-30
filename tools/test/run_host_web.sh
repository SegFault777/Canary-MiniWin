#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Host-side tests for the HTTP response handling and the HTML renderer.
set -euo pipefail
cd "$(dirname "$0")"
export CPATH="$PWD/../../src:$PWD/../../generated/include:$PWD/../../include:$PWD/../.."   # the kernel headers include each other by their path under src/
gcc -O1 -g -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -o /tmp/host_web_test host_web_test.c
/tmp/host_web_test
