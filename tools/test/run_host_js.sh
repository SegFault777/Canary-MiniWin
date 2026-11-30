#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Host-side tests for the JavaScript engine (src/web/js.h) and its DOM glue (src/web/js_dom.h).
set -euo pipefail
cd "$(dirname "$0")"
export CPATH="$PWD/../../src:$PWD/../../generated/include:$PWD/../../include:$PWD/../.."   # the kernel headers include each other by their path under src/
gcc -O1 -g -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -o /tmp/host_js_test host_js_test.c
/tmp/host_js_test
gcc -O1 -g -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -o /tmp/host_js_dom_test host_js_dom_test.c
/tmp/host_js_dom_test
