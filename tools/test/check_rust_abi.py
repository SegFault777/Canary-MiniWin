#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Checks the C <-> Rust boundary of MiniWin: include/kernel/rust.h against the Rust sources and the C definitions.

include/kernel/rust.h is the only place where a function or a type may cross between the two halves. This script reads it and the .rs
files (src/lib.rs lists them) and fails when they disagree, so a change on one side only does not build (build.sh runs it after the Rust
half is built; `--self-test` runs it on deliberately broken copies to prove that it notices):

  * every `#[no_mangle] pub extern "C" fn mwrs_*` has a prototype in rust.h with the same arity, argument types and return type, and
    every mwrs_* prototype has a Rust implementation;
  * every function Rust imports in an `extern "C" { fn mw_rust_*(...); }` block is declared in rust.h with the same signature (a C
    `__attribute__((noreturn)) void` is Rust's `-> !`), and is DEFINED in a .c file of src/ that includes rust.h (so the C compiler checks
    the definition against the declaration too);
  * every `typedef struct { ... } name_t;` of rust.h has a `#[repr(C)] pub struct` in Rust with the same fields in the same order and of the
    same types, and the other way round;
  * the naming rule holds (Rust exports are mwrs_*, C imports are mw_rust_*), and every .rs file under src/ is reached from src/lib.rs.

Type map: u8/u16/u32/i32 are themselves, int is i32, void is (), `T *` is `*mut T`, `const T *` is `*const T`, `char` is u8,
and a typedef'd struct maps to its Rust struct (mwrs_task_info_t -> MwrsTaskInfo; the mapping is derived from the names).

usage: tools/test/check_rust_abi.py [--self-test]        exit status 0 = the boundary is consistent
"""
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
RUST_H = "include/kernel/rust.h"
LIB_RS = "src/lib.rs"

SCALARS = {"u8": "u8", "u16": "u16", "u32": "u32", "i32": "i32", "int": "i32", "char": "u8", "unsigned": "u32"}


def strip_c(s):
    s = re.sub(r"/\*.*?\*/", "", s, flags=re.S)
    s = re.sub(r"//[^\n]*", "", s)
    return re.sub(r"^\s*#[^\n]*", "", s, flags=re.M)


def strip_rs(s):
    return re.sub(r"//[^\n]*", "", s)


def camel(name):                       # mwrs_task_info_t -> MwrsTaskInfo
    base = name[:-2] if name.endswith("_t") else name
    return "".join(p.capitalize() for p in base.split("_"))


def c_type(t, structs):
    """A C type as the Rust spelling it must have, or None when it is not one the boundary allows."""
    t = re.sub(r"\s+", " ", t.strip())
    t = re.sub(r"\s*\*\s*", " *", t).strip()
    ptr = t.endswith("*")
    const = t.startswith("const ")
    if const:
        t = t[6:]
    base = t.rstrip("*").strip()
    if ptr:
        inner = c_type(base, structs) if base != "void" else "u8"
        if inner is None:
            return None
        return ("*const " if const else "*mut ") + inner
    if base in SCALARS:
        return SCALARS[base]
    if base == "void":
        return "()"
    if base in structs:
        return camel(base)
    return None


def split_args(s):
    out, depth, cur = [], 0, ""
    for ch in s:
        if ch in "(<[":
            depth += 1
        elif ch in ")>]":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur)
            cur = ""
        else:
            cur += ch
    if cur.strip():
        out.append(cur)
    return [a.strip() for a in out]


def parse_header(text, errors):
    """-> (functions {name: (ret, [arg types], noreturn)}, structs {name: [field types]}) of rust.h, in Rust spelling."""
    s = strip_c(text)
    structs_raw = {}
    for m in re.finditer(r"typedef\s+struct\s*\{(.*?)\}\s*(\w+)\s*;", s, re.S):
        fields = []
        for decl in m.group(1).split(";"):
            decl = decl.strip()
            if not decl:
                continue
            tm = re.match(r"((?:const\s+)?\w+(?:\s*\*)?)\s+(.*)", decl, re.S)
            if not tm:
                errors.append("rust.h: cannot read the struct field `%s` of %s" % (decl, m.group(2)))
                continue
            for _name in tm.group(2).split(","):
                fields.append(tm.group(1))
        structs_raw[m.group(2)] = fields
    structs = {}
    for name, fields in structs_raw.items():
        conv = [c_type(f, structs_raw) for f in fields]
        if None in conv:
            errors.append("rust.h: struct %s has a field type the boundary does not allow: %s" % (name, fields))
        structs[name] = conv
    s2 = re.sub(r"typedef\s+struct\s*\{.*?\}\s*\w+\s*;", "", s, flags=re.S)
    funcs = {}
    for m in re.finditer(r"((?:__attribute__\(\(\w+\)\)\s*)?)([\w\s\*]+?)\s*\b(\w+)\s*\(([^)]*)\)\s*((?:__attribute__\(\(\w+\)\)\s*)?);", s2):
        attrs = m.group(1) + m.group(5)
        noreturn = "noreturn" in attrs
        ret_c, name, args = m.group(2).strip(), m.group(3), m.group(4).strip()
        ret = c_type(ret_c, structs_raw)
        if noreturn and ret == "()":
            ret = "!"
        if args in ("", "void"):
            arg_types = []
        else:
            arg_types = []
            for a in split_args(args):
                tm = re.match(r"(.*?)\s*\b\w+$", a)          # drop the parameter name
                at = c_type(tm.group(1) if tm else a, structs_raw)
                arg_types.append(at)
        if ret is None or None in arg_types:
            errors.append("rust.h: %s uses a type the boundary does not allow (%s %s(%s))" % (name, ret_c, name, args))
        funcs[name] = (ret, arg_types, noreturn)
    return funcs, structs


def rs_type(t):
    t = re.sub(r"\s+", " ", t.strip())
    t = re.sub(r"\*\s*(mut|const)\s*", r"*\1 ", t)
    return t.strip()


def parse_rust(texts, errors):
    """-> (exports {name: (ret, [args])}, imports {name: (ret, [args])}, structs {Name: [field types]}) from the .rs sources."""
    exports, imports, structs = {}, {}, {}
    for path, text in texts.items():
        s = strip_rs(text)
        for m in re.finditer(r'#\[no_mangle\]\s*pub\s+(?:unsafe\s+)?extern\s+"C"\s+fn\s+(\w+)\s*\((.*?)\)\s*(?:->\s*([^{]+?))?\s*\{', s, re.S):
            args = []
            for a in split_args(m.group(2)):
                am = re.match(r"\w+\s*:\s*(.*)$", a.strip(), re.S)
                args.append(rs_type(am.group(1)) if am else "?")
            exports[m.group(1)] = (rs_type(m.group(3)) if m.group(3) else "()", args, path)
        if re.search(r"#\[no_mangle\]", s) and len(re.findall(r"#\[no_mangle\]", s)) != len(
                re.findall(r'#\[no_mangle\]\s*pub\s+(?:unsafe\s+)?extern\s+"C"\s+fn', s)):
            errors.append('%s: a #[no_mangle] item that is not `pub extern "C" fn` (the boundary has functions only)' % path)
        for blk in re.finditer(r'extern\s+"C"\s*\{(.*?)\}', s, re.S):
            for m in re.finditer(r"fn\s+(\w+)\s*\((.*?)\)\s*(?:->\s*([^;]+?))?\s*;", blk.group(1), re.S):
                args = []
                for a in split_args(m.group(2)):
                    am = re.match(r"\w+\s*:\s*(.*)$", a.strip(), re.S)
                    args.append(rs_type(am.group(1)) if am else "?")
                imports[m.group(1)] = (rs_type(m.group(3)) if m.group(3) else "()", args, path)
        for m in re.finditer(r"#\[repr\(C\)\]\s*pub\s+struct\s+(\w+)\s*\{(.*?)\}", s, re.S):
            fields = []
            for f in split_args(m.group(2)):
                fm = re.match(r"(?:pub\s+)?\w+\s*:\s*(.*)$", f.strip(), re.S)
                if fm:
                    fields.append(rs_type(fm.group(1)))
            structs[m.group(1)] = fields
    return exports, imports, structs


def check(header, rs_texts, c_texts, lib_rs, rs_files_on_disk):
    """The whole comparison on plain text; returns the list of problems (empty = consistent)."""
    errors = []
    hfuncs, hstructs = parse_header(header, errors)
    exports, imports, rstructs = parse_rust(rs_texts, errors)

    for name, (ret, args, path) in exports.items():
        if not name.startswith("mwrs_"):
            errors.append("%s: exported function %s must be named mwrs_*" % (path, name))
        if name not in hfuncs:
            errors.append("%s: %s is exported to C but not declared in %s" % (path, name, RUST_H))
            continue
        hret, hargs, hnoret = hfuncs[name]
        if (hret, hargs) != (ret, args):
            errors.append("%s: %s is (%s) -> %s in Rust but (%s) -> %s in %s" % (path, name, ", ".join(args), ret, ", ".join(map(str, hargs)), hret, RUST_H))
    for name, (ret, args, path) in imports.items():
        if not name.startswith("mw_rust_"):
            errors.append("%s: imported C function %s must be named mw_rust_*" % (path, name))
        if name not in hfuncs:
            errors.append("%s: %s is imported from C but not declared in %s" % (path, name, RUST_H))
            continue
        hret, hargs, hnoret = hfuncs[name]
        if (hret, hargs) != (ret, args):
            errors.append("%s: %s is (%s) -> %s in Rust but (%s) -> %s in %s" % (path, name, ", ".join(args), ret, ", ".join(map(str, hargs)), hret, RUST_H))
        defined = [p for p, t in c_texts.items() if re.search(r"\b%s\s*\([^;{]*\)\s*\{" % re.escape(name), strip_c(t))]
        if not defined:
            errors.append("%s: %s is imported from C but no .c file under src/ defines it" % (path, name))
        for p in defined:
            if not re.search(r'#include\s+"kernel/rust\.h"', c_texts[p]):
                errors.append("%s defines %s but does not include kernel/rust.h (the compiler could not check the definition against the declaration)" % (p, name))
    for name in hfuncs:
        if name not in exports and name not in imports:
            errors.append("%s declares %s, which no Rust file implements (#[no_mangle] pub extern \"C\") or imports (extern \"C\" { fn })" % (RUST_H, name))

    for cname, fields in hstructs.items():
        rname = camel(cname)
        if rname not in rstructs:
            errors.append("%s: struct %s has no #[repr(C)] pub struct %s in Rust" % (RUST_H, cname, rname))
        elif rstructs[rname] != fields:
            errors.append("struct %s: fields in rust.h are (%s) but in Rust (%s)" % (cname, ", ".join(map(str, fields)), ", ".join(rstructs[rname])))
    for rname in rstructs:
        if rname not in {camel(c) for c in hstructs}:
            errors.append("Rust #[repr(C)] struct %s has no typedef in %s" % (rname, RUST_H))

    listed = set(re.findall(r'#\[path\s*=\s*"([^"]+)"\]', lib_rs))
    for p in listed:
        if "src/" + p not in rs_files_on_disk:
            errors.append("%s lists %s, which does not exist" % (LIB_RS, p))
    for f in rs_files_on_disk:
        if f != LIB_RS and f[len("src/"):] not in listed:
            errors.append("%s is not reached from %s (add a #[path] line)" % (f, LIB_RS))
    return errors


def load():
    def read(p):
        with open(os.path.join(ROOT, p), encoding="utf-8") as f:
            return f.read()
    rs_files, c_files = [], []
    for d, _dirs, files in os.walk(os.path.join(ROOT, "src")):
        for f in files:
            rel = os.path.relpath(os.path.join(d, f), ROOT)
            if f.endswith(".rs"):
                rs_files.append(rel)
            elif f.endswith(".c"):
                c_files.append(rel)
    return (read(RUST_H), {p: read(p) for p in rs_files if p != LIB_RS}, {p: read(p) for p in c_files}, read(LIB_RS), set(rs_files))


def self_test():
    header, rs, cs, lib, files = load()
    base = check(header, rs, cs, lib, files)
    if base:
        print("self-test: the real sources are not consistent, so the test cannot start:")
        for e in base:
            print("  " + e)
        return 1
    ffi = next(p for p in rs if p.endswith("sched/ffi.rs"))
    pffi = next(p for p in rs if p.endswith("pmm/ffi.rs"))
    pan = next(p for p in rs if p.endswith("panic.rs"))
    cases = []

    def rs_edit(path, old, new):
        def f():
            r = dict(rs); assert old in r[path], (path, old); r[path] = r[path].replace(old, new, 1)
            return header, r, cs, lib, files
        return f

    def h_edit(old, new):
        def f():
            assert old in header, old
            return header.replace(old, new, 1), rs, cs, lib, files
        return f

    def c_edit(path, old, new):
        def f():
            c = dict(cs); assert old in c[path], (path, old); c[path] = c[path].replace(old, new, 1)
            return header, rs, c, lib, files
        return f
    fatal = next(p for p in cs if p.endswith("irq/fatal.c"))
    cases += [
        ("an argument type changed in rust.h", h_edit("int  mwrs_sched_create(u32 prio,", "int  mwrs_sched_create(int prio,")),
        ("a return type changed in Rust", rs_edit(ffi, "pub extern \"C\" fn mwrs_sched_ticks() -> u32", "pub extern \"C\" fn mwrs_sched_ticks() -> i32")),
        ("an argument added on the Rust side", rs_edit(ffi, "fn mwrs_sched_exit(id: i32)", "fn mwrs_sched_exit(id: i32, why: u32)")),
        ("a prototype removed from rust.h", h_edit("int  mwrs_sched_current(void);", "")),
        ("a prototype nobody implements", h_edit("u32  mwrs_sched_max_tasks(void);", "u32  mwrs_sched_max_tasks(void);\nint  mwrs_sched_nope(void);")),
        ("a new struct with no Rust counterpart", h_edit("typedef struct { u32 state, prio,", "typedef struct { u32 state, prio, base_prio, quantum, runs, cpu_ticks_lo, cpu_ticks_hi, tag; u32 extra; } mwrs_x_t; typedef struct { u32 state, prio,")),
        ("a struct field retyped in Rust", rs_edit(ffi, "pub runs: u32,", "pub runs: i32,")),
        ("noreturn dropped from the C declaration", h_edit("__attribute__((noreturn)) void mw_rust_panic", "void mw_rust_panic")),
        ("the import changed in Rust", rs_edit(pan, "line: u32) -> !;", "line: i32) -> !;")),
        ("the C definition removed", c_edit(fatal, "void mw_rust_panic(", "void mw_rust_panik(")),
        ("the C definition does not include rust.h", c_edit(fatal, '#include "kernel/rust.h"', "")),
        ("a wrongly named export", rs_edit(ffi, "fn mwrs_sched_wake_obj(", "fn sched_wake_obj(")),
        ("a pointer argument changed in rust.h (frames)", h_edit("u32  mwrs_pmm_init(u8 *base,", "u32  mwrs_pmm_init(u32 *base,")),
        ("a return type changed in Rust (frames)", rs_edit(pffi, 'fn mwrs_pmm_alloc(n: u32, owner: u32) -> i32', 'fn mwrs_pmm_alloc(n: u32, owner: u32) -> u32')),
        ("a field dropped from a struct in Rust (frames)", rs_edit(pffi, "    pub reserved: u32,\n    pub foreign_frees: u32,\n", "    pub reserved: u32,\n")),
    ]
    bad = 0
    for label, make in cases:
        errs = check(*make())
        if errs:
            print("  caught   %-48s %s" % (label, errs[0][:90]))
        else:
            print("  MISSED   %s" % label)
            bad += 1
    print("self-test: %d/%d deliberate breakages noticed" % (len(cases) - bad, len(cases)))
    return 1 if bad else 0


def main():
    if "--self-test" in sys.argv:
        return self_test()
    header, rs, cs, lib, files = load()
    errors = check(header, rs, cs, lib, files)
    hf, hs = parse_header(header, [])
    if errors:
        print("C <-> Rust boundary (%s): %d problem(s)" % (RUST_H, len(errors)))
        for e in errors:
            print("  " + e)
        return 1
    print("C <-> Rust boundary: %d functions and %d struct(s) in %s match the Rust sources and the C definitions" % (len(hf), len(hs), RUST_H))
    return 0


if __name__ == "__main__":
    sys.exit(main())
