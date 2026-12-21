#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""mk_uefi_disk.py -- makes the disk image MiniWin boots from under UEFI (1.1-alpha-15-w).

    mk_uefi_disk.py OUT.img --loader BOOTX64.EFI [--loader-name BOOTX64.EFI] --kernel KERNEL.BIN --volume os-image.img [--esp-mb 8] [--id N]

The disk is a GPT disk with two partitions:
  1. the EFI system partition (FAT, `--esp-mb` MB): \\EFI\\BOOT\\<loader-name> (the firmware starts it by that name), \\MINIWIN\\KERNEL.BIN and \\MINIWIN\\BOOT.CFG
     (`base=<first sector of partition 2> id=<install id>`, read by the loader);
  2. the MiniWin volume: a copy of a stock image (build/os-image.img -- the kernel region, the icon catalog, the font pack and the root file system, all at the same
     sector numbers relative to the partition start), with the installation's base sector and id written into its boot sector (bytes 432 and 436, the fields
     the kernel's st_boot_locate() looks for on every disk).
The same tool writes the AArch64 disk (the loader name is BOOTAA64.EFI there). Needs mtools (mformat, mmd, mcopy)."""
import argparse, os, struct, subprocess, sys, tempfile, zlib, uuid

SECTOR = 512
ESP_GUID = uuid.UUID("C12A7328-F81F-11D2-BA4B-00A0C93EC93B")
DATA_GUID = uuid.UUID("0FC63DAF-8483-4772-8E79-3D69D8477DE4")

def run(*a):
    subprocess.run(a, check=True, stdout=subprocess.DEVNULL)

def make_esp(path, size_mb, loader, loader_name, kernel, cfg_text):
    with open(path, "wb") as f:
        f.truncate(size_mb * 1024 * 1024)
    run("mformat", "-i", path, "-v", "MINIWINESP", "::")      # FAT12/16 by size: a FAT32 volume under 33 MB has too few clusters and firmware refuses it
    run("mmd", "-i", path, "::/EFI", "::/EFI/BOOT", "::/MINIWIN")
    run("mcopy", "-i", path, loader, "::/EFI/BOOT/" + loader_name)
    run("mcopy", "-i", path, kernel, "::/MINIWIN/KERNEL.BIN")
    with tempfile.NamedTemporaryFile("w", suffix=".cfg", delete=False) as t:
        t.write(cfg_text)
    try:
        run("mcopy", "-i", path, t.name, "::/MINIWIN/BOOT.CFG")
    finally:
        os.unlink(t.name)

def gpt_entry(type_guid, part_guid, first, last, name):
    return struct.pack("<16s16sQQQ72s", type_guid.bytes_le, part_guid.bytes_le, first, last, 0, name.encode("utf-16-le").ljust(72, b"\0"))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out"); ap.add_argument("--loader", required=True); ap.add_argument("--loader-name", default="BOOTX64.EFI")
    ap.add_argument("--kernel", required=True); ap.add_argument("--volume", required=True)
    ap.add_argument("--esp-mb", type=int, default=8); ap.add_argument("--id", type=int, default=0x55454649)
    ap.add_argument("--poison", action="store_true", help="BOOT.CFG poison=1: the loader fills the free RAM with 0xA5 first (a test for kernels that assume zeroed memory)")
    a = ap.parse_args()

    vol = bytearray(open(a.volume, "rb").read())
    if len(vol) % SECTOR: vol += b"\0" * (SECTOR - len(vol) % SECTOR)
    esp_first = 2048
    esp_sectors = a.esp_mb * 1024 * 1024 // SECTOR
    vol_first = esp_first + esp_sectors
    vol_sectors = len(vol) // SECTOR
    struct.pack_into("<II", vol, 432, vol_first, a.id)                       # the installation's base sector and id (storage.h ST_BOOT_FIELDS_OFF)
    struct.pack_into("<II", vol, 424, 0, 0)                                  # not a live disc
    total = vol_first + vol_sectors + 2048 + 33                              # room behind the volume, then the backup GPT
    with tempfile.TemporaryDirectory() as td:
        esp = os.path.join(td, "esp.img")
        make_esp(esp, a.esp_mb, a.loader, a.loader_name, a.kernel, "base=%d id=%d\n" % (vol_first, a.id) + ("poison=1\n" if a.poison else ""))
        esp_data = open(esp, "rb").read()
    disk = bytearray(total * SECTOR)
    disk[esp_first * SECTOR: esp_first * SECTOR + len(esp_data)] = esp_data
    disk[vol_first * SECTOR: vol_first * SECTOR + len(vol)] = vol
    # protective MBR
    mbr = bytearray(512); mbr[446 + 4] = 0xEE; struct.pack_into("<II", mbr, 446 + 8, 1, min(total - 1, 0xFFFFFFFF)); mbr[446] = 0; mbr[510:512] = b"\x55\xAA"
    disk[0:512] = mbr
    entries = bytearray(128 * 128)
    entries[0:128] = gpt_entry(ESP_GUID, uuid.uuid4(), esp_first, esp_first + esp_sectors - 1, "EFI System")
    entries[128:256] = gpt_entry(DATA_GUID, uuid.uuid4(), vol_first, vol_first + vol_sectors - 1, "MiniWin")
    ecrc = zlib.crc32(bytes(entries)) & 0xFFFFFFFF
    last_usable = total - 34
    guid = uuid.uuid4().bytes_le
    def hdr(cur, other, entries_lba):
        h = bytearray(92)
        h[0:8] = b"EFI PART"
        struct.pack_into("<I", h, 8, 0x00010000); struct.pack_into("<I", h, 12, 92); struct.pack_into("<I", h, 16, 0); struct.pack_into("<I", h, 20, 0)
        struct.pack_into("<Q", h, 24, cur); struct.pack_into("<Q", h, 32, other); struct.pack_into("<Q", h, 40, 34); struct.pack_into("<Q", h, 48, last_usable)
        h[56:72] = guid
        struct.pack_into("<Q", h, 72, entries_lba); struct.pack_into("<I", h, 80, 128); struct.pack_into("<I", h, 84, 128); struct.pack_into("<I", h, 88, ecrc)
        struct.pack_into("<I", h, 16, zlib.crc32(bytes(h)) & 0xFFFFFFFF)
        return bytes(h)
    disk[SECTOR: SECTOR + 92] = hdr(1, total - 1, 2)
    disk[2 * SECTOR: 2 * SECTOR + len(entries)] = entries
    backup_entries_lba = total - 33
    disk[backup_entries_lba * SECTOR: backup_entries_lba * SECTOR + len(entries)] = entries
    disk[(total - 1) * SECTOR: (total - 1) * SECTOR + 92] = hdr(total - 1, 1, backup_entries_lba)
    open(a.out, "wb").write(disk)
    print("mk_uefi_disk: %s  %d sectors (%d KB): ESP at %d, MiniWin volume at %d (id %d)" % (a.out, total, total * SECTOR // 1024, esp_first, vol_first, a.id))

main()
