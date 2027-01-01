/* SPDX-License-Identifier: GPL-3.0-only */
/* mathlib.c -- a small shared library: tools/build_slb.sh sdk/examples/slb/mathlib.c */
int calls;                                              /* a library's globals are each program's own */
static const char *const words[] = { "zero", "one", "two", "three" };      /* pointers in data: what relocation is for */
static int cube_of(int x) { return x * x * x; }

int add(int a, int b) { calls++; return a + b; }
int cube(int x) { calls++; return cube_of(x); }
const char *word(int n) { calls++; return n >= 0 && n < 4 ? words[n] : "many"; }
