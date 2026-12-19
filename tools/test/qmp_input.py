#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""qmp_input.py SOCKET COMMAND... -- drives a QEMU guest's input over QMP (the tablet takes ABSOLUTE positions, which the human monitor cannot send).
   click X Y [double]   move the pointer to pixel X,Y of a 640x480 screen and click (twice with `double`)
   move X Y             just move
   key NAME...          press and release keys (QEMU names: a, ret, ctrl-n, ...)
   type TEXT            type ASCII text
   shot FILE.png        screendump (through the QMP command, converted to PNG)
   sleep S"""
import json, socket, sys, time
sock = sys.argv[1]
s = socket.socket(socket.AF_UNIX); s.connect(sock); f = s.makefile('rw')
f.readline(); 
def cmd(c, **a):
    f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); f.flush()
    while True:
        r = json.loads(f.readline())
        if "return" in r or "error" in r: return r
cmd("qmp_capabilities")
def ev(events): cmd("input-send-event", events=events)
def move(x, y, w=640, h=480):
    ev([{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / (w - 1))}}, {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / (h - 1))}}])
def btn(down): ev([{"type": "btn", "data": {"button": "left", "down": down}}])
a = sys.argv[2:]; i = 0
while i < len(a):
    c = a[i]
    if c in ("click", "move"):
        x, y = int(a[i + 1]), int(a[i + 2]); i += 3; move(x, y); time.sleep(0.3)
        if c == "click":
            n = 1
            if i < len(a) and a[i] == "double": n = 2; i += 1
            for _ in range(n): btn(True); time.sleep(0.08); btn(False); time.sleep(0.12)
    elif c == "key":
        i += 1
        while i < len(a) and a[i] not in ("click", "move", "key", "type", "shot", "sleep"):
            cmd("send-key", keys=[{"type": "qcode", "data": k} for k in a[i].split("-")]); time.sleep(0.15); i += 1
    elif c == "type":
        m = {" ": "spc", "\n": "ret", ".": "dot", "/": "slash", "-": "minus", "$": "shift-4"}
        for ch in a[i + 1]:
            k = m.get(ch, ch.lower()); cmd("send-key", keys=[{"type": "qcode", "data": x} for x in k.split("-")]); time.sleep(0.1)
        i += 2
    elif c == "shot":
        r = cmd("screendump", filename="/tmp/qmp_shot.ppm"); time.sleep(1.2)
        from PIL import Image; Image.open("/tmp/qmp_shot.ppm").save(a[i + 1]); i += 2
    elif c == "sleep": time.sleep(float(a[i + 1])); i += 2
    else: raise SystemExit("unknown command " + c)
