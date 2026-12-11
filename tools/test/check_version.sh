#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The version in include/kernel/version.h must be the one README.md and README_ko.md call current and docs/en/project/CHANGELOG.md lists first.
set -euo pipefail
cd "$(dirname "$0")/../.."
V=$(sed -n 's/^#define MW_VERSION  *"\(.*\)"/\1/p' include/kernel/version.h)
UP=$(sed -n 's/^#define MW_VERSION_UP  *"\(.*\)"/\1/p' include/kernel/version.h)
[ "$(echo "$V" | tr a-z A-Z)" = "$UP" ] || { echo "version.h: MW_VERSION_UP ($UP) is not the upper-case form of MW_VERSION ($V)"; exit 1; }
grep -q "\*\*Current version: $V\*\*" README.md || { echo "README.md does not say 'Current version: $V'"; exit 1; }
grep -q "\*\*현재 버전: $V\*\*" README_ko.md || { echo "README_ko.md does not say '현재 버전: $V'"; exit 1; }
FIRST=$(grep -m1 '^## MiniWin ' docs/en/project/CHANGELOG.md | sed 's/^## MiniWin \([^ ]*\).*/\1/')
[ "$FIRST" = "$V" ] || { echo "docs/en/project/CHANGELOG.md's newest entry is $FIRST, not $V"; exit 1; }
CODE=$(sed -n 's/^#define MW_CODENAME  *"\(.*\)"/\1/p' include/kernel/version.h)
[ -n "$CODE" ] || { echo "version.h: no MW_CODENAME"; exit 1; }
grep -q "codename \*$CODE\*" README.md || { echo "README.md does not say 'codename *$CODE*'"; exit 1; }
grep -q "코드네임 \*$CODE\*" README_ko.md || { echo "README_ko.md does not say '코드네임 *$CODE*'"; exit 1; }
echo "version $V: include/kernel/version.h, README.md, README_ko.md and docs/en/project/CHANGELOG.md agree, and so do the codename ($CODE) in README.md and README_ko.md"
