#!/bin/bash
# Every header under src/ must compile on its own (it includes what it needs): since 1.1-alpha-15 the kernel is not one
# translation unit any more, so a header that only works after main.c's includes is a bug. Usage: tools/test/check_headers.sh [header ...]
cd "$(dirname "$0")/../.."
KC="-m32 -ffreestanding -fno-pie -nostdlib -nostdinc -Isrc -Igenerated/include -Iinclude -I. -fsyntax-only -w -DMW_THEME_FILE=\"ui/themes/classic.h\""
if [ $# -gt 0 ]; then HDRS="$@"; else HDRS=$(find src -name '*.h' | sort); fi
bad=0; n=0
for h in $HDRS; do
    n=$((n+1)); inc=${h#src/}
    out=$(printf '#include "%s"\n' "$inc" | gcc $KC -x c - 2>&1 | grep -m1 -E "error|fatal")
    if [ -n "$out" ]; then bad=$((bad+1)); echo "FAIL $h: ${out#*: }"; fi
done
# the test-hook headers hold code only under -DMW_AUTOTEST_URL: check them in that configuration as well
for h in src/apps/web/autotest.h src/apps/web/page.h; do
    out=$(printf '#include "%s"\n' "${h#src/}" | gcc $KC -DMW_AUTOTEST_URL=\"http://x/y\" -DMW_AUTOTEST_DUMP=300 -x c - 2>&1 | grep -m1 -E "error|fatal")
    if [ -n "$out" ]; then bad=$((bad+1)); echo "FAIL $h (AUTOTEST): ${out#*: }"; fi
    n=$((n+1))
done
echo "$((n-bad))/$n headers compile on their own"
[ $bad -eq 0 ]
