#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# src/platform/acpi/tables.c (the ACPI table reader: RSDP, RSDT/XSDT, checksums, MADT/MCFG/SPCR/GTDT/FADT/HPET) on the real kernel code, against synthetic tables built byte by byte.
set -euo pipefail
cd "$(dirname "$0")"
export CPATH="$PWD/host_stub:$PWD/../../src:$PWD/../../generated/include:$PWD/../../include:$PWD/../.."
gcc -O1 -g -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter -DMW_AARCH64=1 -fsanitize=undefined,address -o /tmp/host_acpi_test host_acpi_test.c
/tmp/host_acpi_test
