#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""rust_target.py IN.json OUT.json -- adapts a custom Rust target specification (config/arch/*.json) to the rustc that is installed (1.1-alpha-15-w.3).

The JSON format of a custom target changes between rustc releases, and a spec written for one is refused by another:
  * `target-pointer-width` and `target-c-int-width` were strings ("32") and are numbers (32) in newer rustc;
  * newer rustc refuses the `+soft-float` target feature on x86 ("incompatible with the ABI") unless the spec also says `"rustc-abi": "x86-softfloat"`; AArch64 says `"abi": "softfloat"`.
Rather than know which release changed what, this tries the combinations (old/new numbers x no / added / added-and-stripped floating-point ABI key), asks the installed rustc (`rustc --print cfg --target`) whether it
accepts each, and writes the first one it does. The files under config/arch/ stay in the oldest form, the one rustc 1.75 (Ubuntu 24.04) reads."""
import json, os, subprocess, sys

def variants(spec):
    arch = spec.get("arch", "")
    for ints in (False, True):
        for mode in ("none", "add", "addstrip"):
            j = json.loads(json.dumps(spec))
            if ints:
                for k in ("target-pointer-width", "target-c-int-width"):
                    if k in j: j[k] = int(j[k])
            feats = [f for f in j.get("features", "").split(",") if f]
            if mode != "none":
                if arch in ("x86", "x86_64"):
                    j["rustc-abi"] = "x86-softfloat"                          # the feature list keeps its +soft-float: the ABI key is what tells rustc that is on purpose
                    if mode == "addstrip": feats = [f for f in feats if f != "+soft-float"]
                elif arch == "aarch64":
                    j["abi"] = "softfloat"
                    if mode == "addstrip": feats = [f for f in feats if f not in ("-fp-armv8", "-neon")]
                else:
                    continue
                j["features"] = ",".join(feats)
            yield j

def main():
    src, dst = sys.argv[1], sys.argv[2]
    spec = json.load(open(src))
    os.makedirs(os.path.dirname(os.path.abspath(dst)), exist_ok=True)
    env = dict(os.environ, RUSTC_BOOTSTRAP="1")
    last = ""
    for j in variants(spec):
        json.dump(j, open(dst, "w"), indent=2)
        r = subprocess.run(["rustc", "-Zunstable-options", "--print", "cfg", "--target", dst], capture_output=True, text=True, env=env)
        if r.returncode == 0:
            return 0
        last = r.stderr.strip().split("\n")[0]
    print("ERROR: this rustc (%s) refuses every form of %s: %s" % (subprocess.run(["rustc", "--version"], capture_output=True, text=True).stdout.strip(), src, last), file=sys.stderr)
    return 1

sys.exit(main())
