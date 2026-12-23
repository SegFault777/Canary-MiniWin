#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""rust_target.py IN.json OUT.json -- adapts a custom Rust target specification (config/arch/*.json) to the rustc that is installed (1.1-alpha-15-w.3).

The JSON format of a custom target changes between rustc releases, and a spec written for one is refused by another:
  * `target-pointer-width` and `target-c-int-width` were strings ("32") and are numbers (32) in newer rustc;
  * that value was renamed to "softfloat" later (rustc 1.100 refuses "x86-softfloat"; seen 15-z.3);
  * newer rustc refuses the `+soft-float` target feature on x86 ("incompatible with the ABI") unless the spec also says `"rustc-abi": "x86-softfloat"`; AArch64 says `"abi": "softfloat"`.
Rather than know which release changed what, this tries the combinations (old/new numbers x no / added / added-and-stripped floating-point ABI key), asks the installed rustc (`rustc --print cfg --target`) whether it
accepts each, and writes the first one it does. The files under config/arch/ stay in the oldest form, the one rustc 1.75 (Ubuntu 24.04) reads."""
import json, os, subprocess, sys, tempfile

def variants(spec):
    arch = spec.get("arch", "")
    for ints in (False, True):
        x86 = arch in ("x86", "x86_64")
        abis = ("x86-softfloat", "softfloat") if x86 else ("softfloat",)          # x86's spelling changed again
        for mode, abi in [("none", None)] + [(m, a) for a in abis for m in ("add", "addstrip")]:
            j = json.loads(json.dumps(spec))
            if ints:
                for k in ("target-pointer-width", "target-c-int-width"):
                    if k in j: j[k] = int(j[k])
            feats = [f for f in j.get("features", "").split(",") if f]
            if mode != "none":
                if arch in ("x86", "x86_64"):
                    j["rustc-abi"] = abi                                      # the feature list keeps its +soft-float: the ABI key is what tells rustc that is on purpose
                    if mode == "addstrip": feats = [f for f in feats if f != "+soft-float"]
                elif arch == "aarch64":
                    j["abi"] = "softfloat"
                    if mode == "addstrip": feats = [f for f in feats if f not in ("-fp-armv8", "-neon")]
                else:
                    continue
                j["features"] = ",".join(feats)
            yield j

BUILTIN = {"aarch64": "aarch64-unknown-none-softfloat", "x86_64": "x86_64-unknown-none"}      # the targets rustc itself ships that are closest to ours: where its own spec says what its LLVM wants

def accepts(path, env):
    """Does this rustc take the spec, down to generating code for it? (`--print cfg` alone misses a data layout that differs from what LLVM expects: that is only found when code is made.)"""
    r = subprocess.run(["rustc", "-Zunstable-options", "--print", "cfg", "--target", path], capture_output=True, text=True, env=env)
    if r.returncode != 0:
        return False, r.stderr.strip().split("\n")[0]
    head = '#![feature(no_core, lang_items)]\n#![no_core]\n#![crate_type = "lib"]\n#![allow(internal_features)]\n'
    sources = (head + '#[lang = "sized"] pub trait Sized {}\n',                                                          # older rustc: one lang item is enough
               head + '#[lang = "pointee_sized"] pub trait PointeeSized {}\n#[lang = "meta_sized"] pub trait MetaSized: PointeeSized {}\n#[lang = "sized"] pub trait Sized: MetaSized {}\n')   # newer: sizedness has a hierarchy
    err = ""
    for src in sources:
        with tempfile.TemporaryDirectory() as td:      # rustc makes a temp dir NEXT TO its output, so "-o /dev/null" only ever worked for root (15-y.1)
            r = subprocess.run(["rustc", "-Zunstable-options", "--target", path, "--emit=obj", "-o", os.path.join(td, "probe.o"), "-"], input=src, capture_output=True, text=True, env=env)
        if r.returncode == 0:
            return True, ""
        err = next((l for l in r.stderr.split("\n") if l.startswith("error")), r.stderr.strip().split("\n")[0])
        if "data-layout" in r.stderr or "target specification" in r.stderr: break          # the spec is at fault, not the test source
    return False, err

def builtin_variants(spec, env):
    """When no spelling of our own spec is accepted: take from rustc's built-in spec for the architecture the fields that depend on its LLVM -- data layout, features, ABI -- and keep the rest of ours."""
    ref = BUILTIN.get(spec.get("arch", ""))
    if not ref:
        return
    r = subprocess.run(["rustc", "-Zunstable-options", "--print", "target-spec-json", "--target", ref], capture_output=True, text=True, env=env)
    if r.returncode != 0:
        return
    b = json.loads(r.stdout)
    for ints in (True, False):
        j = json.loads(json.dumps(spec))
        for k in ("data-layout", "features", "abi", "rustc-abi", "max-atomic-width"):
            if k in b: j[k] = b[k]
        for k in ("target-pointer-width", "target-c-int-width"):
            if k in j: j[k] = int(j[k]) if ints else str(j[k])
        yield j

def main():
    src, dst = sys.argv[1], sys.argv[2]
    spec = json.load(open(src))
    os.makedirs(os.path.dirname(os.path.abspath(dst)), exist_ok=True)
    env = dict(os.environ, RUSTC_BOOTSTRAP="1")
    errors = []
    for candidates in (variants(spec), builtin_variants(spec, env)):
        for j in candidates:
            with open(dst, "w") as f:                      # closed before rustc reads it
                json.dump(j, f, indent=2)
            ok, err = accepts(dst, env)
            if ok:
                return 0
            errors.append(err)
    print("ERROR: this rustc (%s) refuses every form of %s\n  first try: %s\n  last try:  %s" % (subprocess.run(["rustc", "--version"], capture_output=True, text=True).stdout.strip(), src, errors[0], errors[-1]), file=sys.stderr)
    return 1

sys.exit(main())
