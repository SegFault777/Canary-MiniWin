#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""mwsetup.py SCRIPT.iss [-o DIR] -- MiniWin's small Inno Setup: a script becomes an installation package.

    [Setup]
    AppName=My App                 ; required
    AppVersion=1.0
    AppPublisher=me
    DefaultDirName=myapp           ; the folder /progs/<this>/
    OutputBaseFilename=myapp-setup
    OutputFormat=both              ; mwpkg (default), mwp (a setup program that carries the package) or both
    LicenseFile=LICENSE.txt
    AppExe=MYAPP.mwp               ; what the shortcut starts; default: the first .mwp of [Files]

    [Files]
    Source: "build/myapp.mwp"; DestDir: "{app}"; DestName: "MYAPP.mwp"
    Source: "build/mathlib.slb"; DestDir: "{app}\\lib"

    [Icons]
    Name: "{userdesktop}\\My App"; Filename: "{app}\\MYAPP.mwp"       ; any line here offers a desktop shortcut

Paths of Source and LicenseFile are relative to the script. A setup .mwp needs build/setup.mwp (tools/build_mwp.sh sdk/installer/setup.c).
"""
import argparse
import os
import re
import struct
import sys
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PART = re.compile(r"[A-Za-z0-9_-][A-Za-z0-9_.-]{0,26}")
MAX_SETUP = 262144                          # PROG_MAX_BYTES: the most a program file may be


def die(msg):
    sys.exit("mwsetup: " + msg)


def parse(path):
    sections, cur = {}, None
    for n, line in enumerate(open(path, encoding="utf-8-sig"), 1):
        line = line.strip()
        if not line or line.startswith(";"):
            continue
        if line.startswith("[") and line.endswith("]"):
            cur = line[1:-1].lower()
            if cur not in ("setup", "files", "icons"):
                die(f"line {n}: section [{line[1:-1]}] is not supported")
            sections.setdefault(cur, [])
        elif cur == "setup":
            k, eq, v = line.partition("=")
            if not eq:
                die(f"line {n}: expected Key=value")
            sections[cur].append((k.strip().lower(), v.strip()))
        elif cur:
            fields = dict((k.lower(), v) for k, v in re.findall(r'(\w+)\s*:\s*"([^"]*)"', line))
            if not fields:
                die(f'line {n}: expected Name: "value"')
            sections[cur].append(fields)
        else:
            die(f"line {n}: text before the first section")
    return sections


def field(text, cap, what):
    b = text.encode("utf-8")
    if len(b) >= cap:
        die(f"{what} is longer than {cap - 1} bytes")
    return b + b"\0" * (cap - len(b))


def build(script):
    base = os.path.dirname(os.path.abspath(script))
    s = parse(script)
    setup = dict(s.get("setup", []))
    title = setup.get("appname") or die("[Setup] needs AppName")
    folder = setup.get("defaultdirname", re.sub(r"[^A-Za-z0-9_-]", "", title)).replace("{app}", "").lower()
    if not re.fullmatch(r"[a-z0-9_-]{1,27}", folder) or folder in ("setup", "notepad", "setting", "miniweb", "minishell", "minifiles"):
        die(f"DefaultDirName {folder!r}: 1-27 letters, digits, '-' or '_', and not a MiniWin app's name")
    files = []
    for f in s.get("files", []):
        src = os.path.join(base, f.get("source", "").replace("\\", "/"))
        if not os.path.isfile(src):
            die(f"Source {f.get('source')!r} is not a file")
        dest = f.get("destdir", "{app}").replace("\\", "/")
        if dest != "{app}" and not dest.startswith("{app}/"):
            die("DestDir must be {app} or inside it")
        rel = "/".join(p for p in (dest[6:], f.get("destname") or os.path.basename(src)) if p)
        if len(rel) > 47 or not all(PART.fullmatch(p) for p in rel.split("/")) or rel.lower() == "setup.inf":
            die(f"{rel!r} is not a name a package can install")
        files.append((rel, open(src, "rb").read()))
    if not 1 <= len(files) <= 64 or len({r.lower() for r, _ in files}) != len(files):
        die("[Files] needs 1..64 files with different destinations")
    exe = setup.get("appexe") or next((r for r, _ in files if r.lower().endswith(".mwp")), None)
    if not exe or exe.lower() not in {r.lower() for r, _ in files}:
        die("no program: put a .mwp in [Files] (or name it with AppExe)")
    lic = b""
    if setup.get("licensefile"):
        lic = open(os.path.join(base, setup["licensefile"]), "rb").read()
    head = 216 + 60 * len(files)
    offset, table = head + len(lic), b""
    for rel, data in files:
        table += field(rel, 48, rel) + struct.pack("<III", offset, len(data), zlib.crc32(data))
        offset += len(data)
    pkg = struct.pack("<6I", 0x4B50574D, 1, offset, len(files), 1 if s.get("icons") else 0, len(lic))
    pkg += field(folder, 32, "DefaultDirName") + field(title, 48, "AppName") + field(setup.get("appversion", "1.0"), 16, "AppVersion")
    pkg += field(setup.get("apppublisher", ""), 48, "AppPublisher") + field(exe, 48, "AppExe")
    pkg += table + lic + b"".join(d for _, d in files)
    return setup.get("outputbasefilename", folder + "-setup"), setup.get("outputformat", "mwpkg").lower(), pkg


def as_program(pkg, stub):
    """the setup program with the package between its code and its trailer (ABI 4.1)"""
    if len(stub) < 32 or stub[-32:-28] != b"MWPX":
        die("the setup program has no trailer")
    return stub[:-32] + pkg + struct.pack("<II", len(pkg), 0x4F50574D) + stub[-32:]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("script")
    ap.add_argument("-o", "--output", default="build", help="output folder (default: build)")
    ap.add_argument("--stub", default=os.path.join(ROOT, "build", "setup.mwp"))
    a = ap.parse_args()
    name, fmt, pkg = build(a.script)
    if fmt not in ("mwpkg", "mwp", "both") or not re.fullmatch(r"[A-Za-z0-9_-]{1,26}", name):
        die("OutputFormat is mwpkg, mwp or both; OutputBaseFilename is 1-26 letters, digits, '-' or '_'")
    os.makedirs(a.output, exist_ok=True)
    out = []
    if fmt in ("mwpkg", "both"):
        out.append((name + ".mwpkg", pkg))
    if fmt in ("mwp", "both"):
        if not os.path.isfile(a.stub):
            die("build the setup program first: tools/build_mwp.sh sdk/installer/setup.c")
        prog = as_program(pkg, open(a.stub, "rb").read())
        if len(prog) > MAX_SETUP:
            die(f"the setup program would be {len(prog)} bytes; a program has at most {MAX_SETUP}: use OutputFormat=mwpkg")
        out.append((name + ".mwp", prog))
    for fname, data in out:
        open(os.path.join(a.output, fname), "wb").write(data)
        print(f"mwsetup: {os.path.join(a.output, fname)} ({len(data)} bytes)")


if __name__ == "__main__":
    main()
