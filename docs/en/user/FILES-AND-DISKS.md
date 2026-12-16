# Files, programs and disks

## Directories, documents and programs

MiniWin has a real file system, **MWFS**: directories inside directories, files that can be created, copied, moved and deleted,
and as many documents and programs as the disk has room for (the four-document limit of the early versions is gone).

* `/` is the system's own disk. It has a fixed set of folders, like a Unix system:

  | folder | what it is | who may change it |
  |---|---|---|
  | `/boot` `/dev` `/etc` `/bin` `/lib` `/sys` `/proc` | boot files, devices, settings (`/etc` holds the root password), programs and libraries of the system, kernel information | **root only** |
  | `/var` | logs, caches, state | **root only** |
  | `/home/docs` | your documents (what Notepad saves and the desktop shows) | everyone |
  | `/home/dwns` | downloads | everyone |
  | `/home/start` | the shortcuts of the Start menu | everyone |
  | `/progs` | the programs of the system, the `.MWP` files | everyone |
  | `/tmp` | scratch files | everyone |
  | `/mnt` | where other disks are mounted (see below) | `part mount` |

  Anyone can **look** at every folder. **MiniFiles, Notepad and programs always work as a user**: in the root-only folders, and at the
  top level of `/` itself, they can only show things (MiniFiles says *read-only* in the status bar). To change those you open
  **MiniShell**, type `root` (the first time you choose the root password), `cd` to the folder and work there; `user` gives the
  privilege back. The top-level folders themselves cannot be renamed or deleted by a user either.
* **MiniShell** is where you move around: `ls`, `cd`, `pwd`, `mkdir`, `cat`, `cp`, `mv`, `rm`, `touch`. The prompt always shows
  who and where you are (`guest@Home-PC:/home/docs$`). See [TERMINAL.md](TERMINAL.md).
* **MiniWeb can be open up to four times** too, each with its own page and history, but only the window you used last is alive: the others show the page as they were left (a load
  still running in one is stopped when you click another) and come back to life when you click them.
* **MiniFiles can be open up to four times** (every open -- the desktop icon, the Start menu -- is a new window, in `/`): each window has its own folder, selection and
  rename, they share the Copy / Cut clipboard, and a change made in one shows in the others. With all four open, the status bar says so.
* Notepad saves into `/home/docs`; the documents (up to 64 of them are shown) appear as desktop icons and in MiniFiles. A document can
  be up to 4 KB, a program up to 60 KB.
* Programs are put into a disk image *before* it is started, with the tools in `tools/` (see [MWP-PROGRAMS.md](../dev/MWP-PROGRAMS.md)),
  or copied into `/progs` with `cp`; they appear as desktop icons, in MiniFiles and in `apps`, and run -- in a window -- with a double-click or `run <name>`.
* **Names:** up to 31 characters from `A-Z a-z 0-9 . _ - ,`, not starting with a dot; capital letters do not matter when you type a name.
* **Power cuts:** a save writes the new version completely before the name is switched over, so a cut leaves the old file or the new
  one, never a mixture; at worst some unreachable leftovers stay behind, and `part check <id> fix` gives them back.
  A file whose bytes no longer match what was saved (a failing disk) is refused instead of opened.

## Other disks: `part`

Any partition or whole disk MiniWin can see can get its own MWFS volume and be attached under `/mnt`:

    part list                  # what disks and partitions there are
    part format ide202         # an empty MWFS volume (asks YES: everything on it is erased)
    part mount ide202          # it now appears as /mnt/ide202
    cp /home/docs/NOTE.TXT /mnt/ide202
    part unmount ide202

`part` can also look at a partition (`info`), check a volume (`check`, `check ... fix`), and on MBR disks create, delete, set the
active flag or type of, and merge partitions. Details in [TERMINAL.md](TERMINAL.md). Partition tables are only ever written on MBR
disks, only for primary partitions 1-4, and never for anything overlapping the system MiniWin is running from.

## Disks MiniWin understands

MiniWin starts from any of these and finds the disk it started from by itself:

| kind | examples |
|---|---|
| IDE hard disk (`ide1`..`ide4`) | QEMU's default disk, VMware/VirtualBox "IDE" |
| SATA / AHCI (`sata1`...) | VirtualBox "SATA", VMware "SATA", QEMU `-device ich9-ahci` |
| SCSI, LSI Logic (`scsi1`...) | VMware "LSI Logic" / "LSI Logic SAS", VirtualBox "LsiLogic" |
| NVMe SSD (`nvme1`...) | VMware 17 NVMe, QEMU `-device nvme` |
| floppy (`fd1`) | the 1.44 MB floppy image, when MiniWin was started from it |
| CD/DVD (`cd1`...) | any IDE CD/DVD drive with a disc (read-only) |

USB **keyboards, mice and tablets** work, and so do **USB sticks and disks on an xHCI controller** (they are `usb1`, `usb2`, ... below; see
"USB storage"). The **ids** (`sata2`,
`nvme1`, ...) name a disk; two more digits name a partition (`sata203` = partition 3 of the second SATA disk, `sata200` = the whole
disk). The full rules are in [STORAGE-IDS.md](../dev/STORAGE-IDS.md).

## USB input

MiniWin drives the three kinds of USB host controller: **xHCI** (USB 3), **EHCI** (USB 2) and **OHCI** (USB 1.1; also the
companion that low- and full-speed devices behind an EHCI controller are handed to), and the keyboard, mouse and "USB tablet"
(absolute pointer) devices on them, with the mouse wheel. They are found at start-up and hot-plugging is noticed. `lsusb` lists what
was found. Not supported: USB hubs (a device behind one is invisible), USB sticks and disks on Intel UHCI controllers (keyboards, mice and tablets work there), and everything that is
not a keyboard, a pointer or a mass storage drive.

## USB storage

A USB stick, card reader or USB disk that is plugged into an **xHCI** (USB 3), **EHCI** (USB 2) or **OHCI** (USB 1.1) controller shows up as **`usb1`, `usb2`, ...** (up to four, in the
order they were plugged in) and then works like any other disk: `part list`, `part format usb100` (the whole drive), `part mount usb100`
(it appears as `/mnt/usb100`), `part check`, `cp`, `ls`, `cat`, and Files. Plug it in before or after the start. `lsusb` lists it as
`storage`. Only drives with 512-byte sectors and up to 2 TB are used. A drive that is
unplugged while mounted stops answering; unmount first. Written in the QEMU xHCI, EHCI and OHCI models (`-device usb-storage`); real sticks and the VMware /
VirtualBox models have not been tried.

## Installing MiniWin onto another disk

See [INSTALLING.md](INSTALLING.md). **It erases what is on the target** (after you type `YES`), so read `os-inst list` carefully.

## Network cards

Intel **e1000** family (QEMU's `e1000`, VMware "e1000", VirtualBox "Intel PRO/1000" cards) and **Realtek RTL8139**. The network is
configured automatically (DHCP). Not supported: VMware vmxnet3 and e1000e, VirtualBox PCnet and virtio-net.
