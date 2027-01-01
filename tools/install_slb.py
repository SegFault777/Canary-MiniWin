#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""install_slb.py IMAGE FOLDER FILE.slb -- puts a library into the image: FOLDER is a program's name (/progs/<name>/lib/) or "/lib"."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mwfs  # noqa: E402
from install_mwp import read_define  # noqa: E402

if len(sys.argv) != 4:
    sys.exit(__doc__)
image, folder, path = sys.argv[1:]
v = mwfs.Vol(image, read_define("src/fs/mwfs/fs.h", "MW_ROOTFS_LBA"), read_define("src/fs/mwfs/fs.h", "MW_ROOTFS_STOCK_SECTORS"))
v.open()
target = ("/lib" if folder == "/lib" else f"/progs/{folder.lower()}/lib") + "/" + os.path.basename(path)
parent = target.rsplit("/", 1)[0]
v.mkpath(parent)
if v.lookup(v.walk(parent), os.path.basename(path)):
    v.unlink(target)
v.put(target, open(path, "rb").read())
print(f"Installed {path} as {target}")
