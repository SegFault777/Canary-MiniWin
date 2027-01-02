# Changelog

## MiniWin 1.1-alpha-15 (2026-12, in progress)

* **Installation packages** (1.1-alpha-15-aq; SDK 4.1, API v5.1, ABI v4.1). `tools/mwsetup.py` turns an Inno Setup style script into a `.mwpkg` or a setup `.mwp`; double-clicking either starts
  **MiniWin Setup**: welcome, license, shortcut choice, install, and **Remove** when run again. Programs get `sys.app_file`.

* **Packages with several files, up to 240 KB each** (1.1-alpha-15-ap). A package's index entry may list up to 8 more `files` (a library in `lib/`, data); `mwpm` downloads and checks every one
  before any replaces what is installed, and `remove` and `upgrade` delete the ones that are gone. One file may be 240 KB (before: 60 KB), so large programs can be packages.

* **Shared libraries, `.slb`** (1.1-alpha-15-ao). `tools/build_slb.sh` makes a library; a program opens it from its folder, its `lib/` or `/lib` with `mw_lib_open()` and calls what `mw_lib_sym()` finds.
  The loader is in the SDK (`mw_slb.h`), so the kernel is unchanged; each program has its own copy in memory. Example: `sdk/examples/slbdemo.c`.

* **SDK 4.0, API v5, ABI 4: large programs** (1.1-alpha-15-an). A program marked `@mwp large` is a ring-3 program of up to **256 KB** (code, data and zeroed globals; before: 60 KB and no
  zeroed globals), loaded at `0xA0000000` in its own address space. **API v5** adds `sys.app_dir`, the folder the program's file is in. Programs built before run as they did. 32-bit only;
  the 1.44 MB floppy has about 99 KB free, so a bigger file needs a bigger volume.

* **A folder for every program** (1.1-alpha-15-am). The programs live in `/progs/<name>/<name>.mwp`; anything else in the folder is the program's own. Names on screen and in `run` are
  unchanged (`run hello` and `run hello.mwp` both work), and a program put straight into `/progs` still runs. Shared libraries and larger programs come in the next steps.

* **Lower-case extensions, renaming them, and any file in Notepad** (1.1-alpha-15-al). A file's extension is written and shown in lower case (`NOTEPAD.mwp`, `.lnk`, `.txt`); `.MWP` or `.LNK`
  still work, and a volume made before needs no conversion. **Rename** edits the whole name, extension included, on the desktop too. **Open With** is offered for every file, a `.txt` opens in
  Notepad by a double click from any folder, and a file that is not text or is too long opens as a copy of its first 4 KB.

* **Create Shortcut, Open With, and dragging out of MiniFiles** (1.1-alpha-15-ak). **New > Shortcut** (desktop and MiniFiles) opens a two-step wizard after the Windows 95 one, with **Browse...**.
  A file's menu has **Open With**: Notepad and the programs of `/progs` (which get the path as their argument), **Search with mwpm** (types `mwpm search` into MiniShell) and **Choose another app...**,
  which can remember the choice for that kind of file (`/etc/OPENWITH.CFG`). A file or folder dragged from MiniFiles to the desktop is moved there; a program or a protected item gets a shortcut.
  Fixed: a command typed into a new MiniShell for you no longer lands in its password field.

* **Drag the icons, and a Trash Can** (1.1-alpha-15-aj). Desktop icons can be dragged to another cell of the grid and stay there after a restart (`/etc/DESKTOP.POS`). The desktop has a Trash Can:
  drag an icon onto it, or choose **Delete**; MiniFiles' Delete moves things there too. The can is the folder `/trash`: **Restore** puts an item back where it was, deleting inside it is for good,
  and **Empty Trash Can** erases everything. Delete now works on any desktop item, not only shortcuts. MiniShell's `rm`, programs and other volumes still delete at once.

* **The desktop is the folder `/usr/desk`** (1.1-alpha-15-ai). Only what is in that folder has an icon: a new program or document no longer appears by itself. A `.LNK` file is a shortcut (its one line is a
  path, a program's name or a MiniShell command) and is drawn with an arrow. The first start makes shortcuts to the five built-in apps, which now have files in `/progs` too. Right-click: **Create
  Shortcut** and **Delete** (shortcuts only) on the desktop; **Rename** (the icon keeps its place); **Create Shortcut Here** and **Shortcut on Desktop** on any item in MiniFiles. Not yet: dragging icons, the Trash Can, the Create Shortcut
  wizard, Open With.

* **Room in the BIOS kernel** (1.1-alpha-15-ah). The packer now turns the relative targets of call and jmp instructions into absolute ones before compressing, and stage 2 turns them back after unpacking.
  The packed 32-bit kernel went from about 516 KB (of 512 KiB) to 497,832 bytes (gcc 13, rustc 1.75).

* **Programs in windows get the arrow keys** (1.1-alpha-15-ag). Arrows, Home, End and Delete are negative key numbers, and the queue of a window dropped everything that was not positive: a program in a window
  never saw them (only `run -f` did), so TETRIS could not be steered with the arrows. Found while writing the Text Editor+ package.

* **mwpm: dependencies and upgrade** (1.1-alpha-15-af). `mwpm install` installs what a package depends on first, `mwpm remove` refuses a package another one needs, and `mwpm upgrade [name]` brings
  installed packages to the newer version of the list. A failed upgrade keeps the old installation. Tested: an installed drive keeps packages across restarts; the Live CD keeps nothing and does not write
  the machine's disk.

* **mwpm installs and removes packages** (1.1-alpha-15-ae). `mwpm install <name>` downloads the program, writes it to `/progs/<name>/` only when its size and SHA-256 match the package list, and `run <name>`
  or the desktop icon starts it. `mwpm remove <name>` takes it away. `/progs/<name>/` is listed as the program `<name>`, so it does not collide with the built-in `HELLO.MWP`.

* **The mwpm test runs with today's date** (1.1-alpha-15-ad.3). Its handshake with GitHub failed in CI because the screen tests' fixed guest date (2026-01-02) is before the server's certificate begins:
  MiniWin was right to refuse it. `tools/test/qemu_plain.sh` takes `QEMU_RTC` now.
  * 15-ad.4: the usage lines of `mwpm` fit the shell's window.

* **mwpm, the MiniWin Package Manager: looking things up** (1.1-alpha-15-ad). In MiniShell, `mwpm update` (root) downloads the index of
  [MiniWin-Packages](https://github.com/SegFault777/MiniWin-Packages) over HTTPS into `/var/lib/mwpm`, `mwpm search [word]` and `mwpm info <name>` read it. Installing comes next. On a Live CD the list
  is in RAM and gone after a restart.

* **CI cannot sit in its setup any more** (1.1-alpha-15-ac.1). One job spent its whole 30 minute limit installing tools, twice. Every download step of `tools/ci/setup.sh` now has a time limit and two more
  tries, and reports its duration on the run's page; the workflow limits the step to 15 minutes. The multi-window screenshot job, which judges nothing and took longest, runs only when started by hand.

* **File calls can be preempted** (1.1-alpha-15-ac). A program's file read or write is now interrupted between two data sectors, so a long transfer no longer holds the whole machine. The call holds a file
  lock: another program's file call waits for it, and the desktop, before it touches a disk (also `kill`, unmount, restart and shutdown), runs that program until it has let go. `ps` shows how many
  file calls were preempted and how often something waited.

* **Kernel preemption, first stage** (1.1-alpha-15-ab). The timer now takes a program off the CPU while it is inside the kernel too, in sections that touch only that program's memory: filling and
  drawing rectangles, bevels, and zeroing a new heap block. The rest of the kernel (files and disks, the allocator, fonts, clipboard) is still not preempted: it needs locks first. `ps` shows how many
  preemptions happened in the kernel; `spin.mwp` now draws in its endless loop, so nearly all of its are.

* **`kill <id>`, and room in the BIOS kernel** (1.1-alpha-15-aa). MiniShell ends a running program by the id `ps` shows, as its close button would; a window that runs a part of MiniWin itself (INSTALL,
  START MENU) is refused. (A program's heap was already limited to 4 MB in 64 blocks.) The kernel image is compressed with an optimal LZ4 parse (`tools/lz4opt.py`, the same block format, so the boot
  code is unchanged): the packed 32-bit kernel went from 521,648 to 508,852 bytes with gcc 13 and rustc 1.75, where newer compilers had left less than 800 bytes of the 512 KB.

* **Build from Windows or CMake, and CI on every push** (1.1-alpha-15-z). `build.bat` in the root runs the build inside WSL (targets `all`, `x86_64`, `aarch64`, `run`, `setup`, `clean`); `CMakeLists.txt` is a
  front end with the same targets and more (`check`, `host_tests`). Neither is a second build: both run `build.sh`. `.gitattributes` keeps the shell scripts LF and `build.bat` CRLF, whatever git's
  `core.autocrlf` says. `.github/workflows/ci.yml` builds and tests every push (see TESTING). `xorriso` was missing from `tools/check_tools.sh` and from the README's package list although
  `tools/install_all.sh` needs it; both name it now.
  * 15-z.1: the first CI run failed in `tools/ci/setup.sh`: Ubuntu's `gcc-multilib` conflicts with the AArch64 cross compiler. It installs the versioned `gcc-13-multilib` (and the `/usr/include/asm` link)
    instead, and `tools/check_tools.sh` no longer advises a pair that removes one another. The Windows job uses WSL 1: its setup under WSL 2 ran into the 45 minute limit.
  * 15-z.2: a failed test in CI names its failing lines on the run's page (`tools/ci/retry.sh` repeats them as annotations).
  * 15-z.3: rustc 1.100, the current stable, refused `config/arch/i686-miniwin.json` in every form `tools/rust_target.py` knew: the ABI value `x86-softfloat` is now `softfloat`. Both are tried. Anyone who kept
    rustup up to date could not build; CI's new-toolchain job found it.

* **The build works again for an ordinary user** (1.1-alpha-15-y.1). `./build.sh` stopped at step 3b with "this rustc refuses every form of config/arch/i686-miniwin.json: couldn't create a temp dir: Permission
  denied ... /dev/rmeta...". `tools/rust_target.py` checked each candidate spec by compiling to `/dev/null`, and rustc creates a temporary directory beside its output: only root can do that in `/dev`. The
  probe now writes into its own temporary directory, the error shows the first and the last attempt instead of the last alone, and `tools/test/run_host_rust_target.sh` runs the tool as an ordinary user.

* **Strict about the machine, not just the emulator** (1.1-alpha-15-y). QEMU forgives what a real machine does not: RAM full of zeros, a PIT and a PS/2 controller that are always there, devices at addresses the
  kernel knew by heart, a wait loop that is long enough because the emulator is fast. What changed:
  * **ACPI tables are read, checked and used** (`src/platform/acpi/tables.c`, not an AML interpreter and not uACPI/ACPICA: those are 20,000 to 100,000 lines for a feature the kernel needs a dozen fields of). The RSDP
    comes from the UEFI loader (or, on a BIOS boot, from a scan of the BIOS areas), is checksummed, and the RSDT/XSDT is walked with every pointer, length and checksum validated; a table that fails is skipped and
    reported, never followed. The facts the kernel needs go into one structure: the MADT's interrupt controllers (local APIC, I/O APICs, source overrides; the ARM GIC and its version), the MCFG's PCI window, the SPCR's
    serial console, the GTDT's timer interrupt, the FADT's power registers, boot flags and "hardware-reduced" bit, the HPET. `tools/test/run_host_acpi.sh` builds tables byte by byte and checks every offset and every
    rejection (31 checks). The 32-bit BIOS kernel reads only the FADT and the HPET: it has a 512 KB budget.
  * **AArch64 no longer knows QEMU's addresses by heart** (`src/arch/aarch64/boot/platform.c`): the UART (SPCR), PCI's ECAM window and bus count (MCFG), the GIC distributor and its CPU interface or redistributors
    (MADT), the timer interrupt (GTDT) and whether PSCI is called by HVC or SMC (FADT) are taken from the tables; what the firmware does not describe keeps the QEMU value and the serial log says so. **GICv3** is
    supported besides GICv2 (system-register CPU interface, the redistributor found by its affinity and woken with a time limit). The RTC's PL031 address is verified by its PrimeCell ID registers, and not touched
    at all unless the tables are QEMU's. An MADT GICC field read from the wrong offset was caught by the boot-time tick check described below, not by a person.
  * **x86-64 gets the APIC** (`src/arch/x86_64/irq/apic.c`): the local APIC (xAPIC in memory and x2APIC in MSRs: firmware on bigger machines leaves the CPU in the second mode) and its timer, calibrated against the ACPI
    clock, are the tick; the 8259s are masked completely and the PIT is the fallback. The I/O APIC is reset with every input masked and `apic_route_isa()` programs an input honouring the MADT's overrides; the
    boot-time self-check sends the PIT through it for 20 ms and reports how many interrupts arrived.
  * **Time is measured in time** (`mw_timebase_init()`, `mw_time_us()`, `mw_delay_us()` and `MW_WAIT_US(cond, us)` in `delay.h`): the clock is the ARM generic counter, the HPET or the ACPI PM timer (the first that counts;
    otherwise the PIT as before), and nine "wait for the device" loops that counted iterations (the e1000 and RTL8139 reset and transmit waits, the PS/2 controller, the ACPI power-off) now have time limits, with the
    waits the hardware manuals ask for (5 ms after an e1000 reset). `delay_ms()` uses the same clock. A machine without an 8042 (the FADT says so, or the port reads as empty) skips PS/2 instead of waiting for it.
  * **Nothing is taken on trust at boot**: after the tick is started the kernel waits 50 ms by the clock and checks that the interrupt arrived about 50 times (GIC, local APIC); a silent timer is reported and,
    on x86-64, replaced by the PIT. `BOOT.CFG` `poison=1` (`MW_POISON=1 tools/build_x86_64.sh` or `build_aarch64.sh`) makes the UEFI loader fill every free page of RAM with 0xA5 before the kernel starts, to find code that
    assumes zeroed memory (the kernel's `.bss` is cleared by the kernel itself).
  Not done: the kernel's fixed memory map is still fixed (it is relocated by `MW_RAM_BASE`, not computed: its DMA buffers, back buffer and arenas are at addresses `memmap.h` lists); cache maintenance for DMA on AArch64
  (ACPI platforms of the server class are cache-coherent by specification, and a board that is not needs a device tree this kernel does not read); the AML interpreter (the `_S5` package is still found by pattern; a clock or a
  device that only the DSDT describes is not found); MSI/MSI-X; using the I/O APIC for a driver; SMP; real hardware. The 32-bit BIOS kernel has no APIC (no budget left).

* **MiniWin runs on AArch64** (1.1-alpha-15-x), on QEMU's `virt` machine, booted by UEFI (AAVMF). `tools/build_aarch64.sh` builds the kernel with `aarch64-linux-gnu-gcc` from the same sources
  (`-DMW_AARCH64`, `src/arch/aarch64/`): `kentry.S` (stack, `.bss`, MMU, exception vectors), `mmu.c` (an identity map in four 1 GB blocks with the right memory types: device, RAM write-back cached, device),
  `vectors.c` (the fault report through the same `cpu_fault()` screen as the x86 kernels, and a 1 kHz tick from the ARM generic timer through the GICv2), `bootnote.c`, and a `paging` that says "no" honestly
  (no guard pages, no read-only image and no address spaces yet). The UEFI loader is the one of 15-w with an AArch64 half (`src/arch/aarch64/boot/handoff.c`, `BOOTAA64.EFI`): the firmware's page tables
  mark the kernel's memory no-execute, so the loader writes the kernel back to memory, switches the MMU and caches off and branches; the kernel makes its own tables. RAM starts at 0x40000000 there, so the fixed
  memory map of the x86 kernel is placed that far up: `MW_RAM_BASE` (0 on a PC) is added to every fixed address in `memmap.h`, `vga.h` and `mm.h`, and the notes the BIOS loader leaves in low memory (the RAM size,
  the video mode, the installation's base and id) are read at the same offsets from it (`MW_BIOS_RAMKB`, `MW_BIOS_VBE`). No I/O ports exist on AArch64: `inb`/`outb` read back "nothing there", which is what the drivers
  for PC-only hardware (the PS/2 controller, IDE, the floppy controller, the PIC) already treat as an absent device; PCI configuration is read through ECAM (0x3F000000, 16 buses), the serial port is the PL011, the
  clock the PL031, power-off and reset are PSCI calls, and the busy-wait delays run from the generic timer's counter. What works, checked on QEMU: the desktop at 640x480 on the firmware's frame buffer (QEMU's `ramfb`),
  the NVMe disk with the MiniWin volume, the font pack, the xHCI controller with a USB keyboard and tablet, the clock, Notepad and the other built-in windows, and an e1000 network card (QEMU's `virt` offers virtio-net by default, which this kernel has no driver for: `qemu_aarch64.sh` asks for the e1000) that gets its address by DHCP.
  **Programs do not run**: `.MWP` files are x86 machine code, so `pw_launch_args()` refuses them with a message instead of executing them. Also new: `tools/check_tools.sh uefi|aarch64` checks the extra tools
  (clang, lld-link, mtools, the cross compiler) before those builds start, and `tools/rust_target.py` now makes the AArch64 Rust target spec work with rustc 1.75 to 1.97 (it generates code once to see whether the spec's
  data layout is what that LLVM wants, and takes the fields that depend on it from rustc's own `aarch64-unknown-none-softfloat` when it is not).
  Not done: programs (an AArch64 SDK or an emulator), guard pages and a read-only kernel, address spaces, USB mass storage and the network not tried, AHCI as the boot disk (the firmware has no driver for it: NVMe or
  USB), a PCI window above 4 GB (`highmem=off`), the GICv3, real hardware, the Raspberry Pi and other boards, device trees.

* **A stray file removed** (1.1-alpha-15-w.4). 1.1-alpha-15-w.3 committed `rustc-ice-<date>.txt`, a crash report rustc had written into the work tree during a test run on a mismatched toolchain. It is deleted and
  `rustc-ice-*.txt` is in `.gitignore`.

* **The Rust half builds with newer rustc** (1.1-alpha-15-w.3). With a current rustc, step 3b died with "error loading target specification: target-pointer-width: invalid type: string "32", expected u16":
  the JSON format of a custom target changed (the widths are numbers now; the soft-float x86 ABI is a `"rustc-abi"` key, AArch64's an `"abi"` key; rustc 1.97 wants `-Zunstable-options` for a custom target and
  cargo 1.97 `-Z json-target-spec`). `tools/rust_target.py` now adapts `config/arch/*.json` (which stay in the form rustc 1.75 reads) to the installed rustc by trying the forms and keeping the first one
  `rustc --print cfg` accepts, and `tools/build_rust.sh` passes the flags the newer cargo and rustc ask for (cargo's is detected, so older cargo is not given a flag it does not know). Found on the way: the copy of
  the standard library sources in `build/rust-src` was kept for ever, so after a rustc upgrade the old sources met the new compiler and failed with hundreds of "cannot find trait" errors; the copy is now stamped with
  the compiler's version and made again when it changes. Checked with rustc 1.75, 1.85, 1.91 and 1.97: the whole of `./build.sh` succeeds with each (the packed kernel is 518,110 to 518,969 of 524,288 bytes), and the
  i686 and x86-64 Rust halves build with 1.97. rustc 1.91 and 1.97 still print a warning that the `soft-float` feature must be on "to ensure the ABI": it is a future-incompatibility notice, not an error.

* **A build pre-flight check** (1.1-alpha-15-w.2). On a machine without Rust, `./build.sh` ran for a minute and died at step 3b with "cargo not found" -- after the 1.1-alpha-15-w.1 fix had let it get that far --
  because the README listed `nasm`, `gcc-multilib` and Pillow but never said the kernel's Rust half needs `cargo`, `rustc` and `rust-src`. `tools/check_tools.sh` now runs before the first step and reports every missing
  tool at once (nasm, python3 and Pillow, a gcc that builds 32-bit code, ld with elf_i386, objcopy, cargo, rustc 1.75 or newer, rust-src) with the one `apt install` line that fixes it; the README says the same.
  `tools/rust_path.sh` also finds a rustup-installed cargo under `~/.cargo/bin` when the shell that runs the build does not have it on its PATH (a script, an IDE, `sudo -u`).

* **Builds with GCC 14** (1.1-alpha-15-w.1). GCC 14 turns "implicit declaration of function" from a warning into an error, and two files had been calling a function whose header they did not include since
  1.1-alpha-15-u: `apps/notepad/windows.c` (`web_activate()`, apps/web/ctx.h) and `apps/startmenu_add.c` (`term_open_new()`, apps/terminal.h). GCC 13, which every build here ran on, let them through with a warning, so
  `./build.sh` stopped at the first of them on a newer toolchain. Both now include the header. The whole tree was compiled for i386 and x86-64 with `-Werror=implicit-function-declaration -Werror=implicit-int
  -Werror=int-conversion -Werror=incompatible-pointer-types` (the other things GCC 14 made errors): nothing else is left.

* **MiniWin runs on x86-64, booted by UEFI** (1.1-alpha-15-w). The same sources build a 64-bit kernel (`tools/build_x86_64.sh`, `build-x86_64/`): `-m64` code in long mode, linked at 0x900000
  like the 32-bit one, with a 2 MB region (`MW_KERNEL_END` 0xB00000; `KERNEL.BIN` is a flat 860 KB binary, nothing is packed) and all the addresses the drivers use still below 4 GB, which is why their `u32` addresses
  did not have to change (the pointer-to-integer casts are the one warning class switched off, on purpose). What is new is the architecture layer: `src/arch/x86_64/` (the long-mode entry and exception
  stubs, four-level paging with the same promises as the i386 one -- no page 0, a read-only image, guard pages, an address space per program) and `#ifdef MW_X86_64` in the shared arch files
  (timer, coroutine switch, ring 3, IDT). Programs and the SDK did not change: the 32-bit `.MWP` programs run in **compatibility mode** (GDT 0x2B/0x33) and enter the kernel with `int 0x80`.
  The kernel is started by **a UEFI loader** (`src/boot/uefi/loader.c`, `BOOTX64.EFI`, built by `tools/build_uefi.sh` with clang and lld-link, no EDK II or gnu-efi): it picks a 32-bit
  graphics mode (640x480 first), reads `\MINIWIN\KERNEL.BIN` and `BOOT.CFG` from the EFI system partition, measures the RAM, leaves the boot services, builds an identity map, leaves
  the BIOS loader's notes in low memory (RAM size, a VBE block, the installation's base sector and id) so the drivers did not change, and jumps in. `tools/mk_uefi_disk.py` makes the disk: GPT, a FAT16 system
  partition, and the MiniWin volume (a copy of `build/os-image.img`) as the second partition with its base and id in its boot sector. The BIOS path is untouched: the 32-bit kernel still boots
  from the floppy image, the hard disk, the ISO and the USB stick, and a 64-bit kernel does not need the 512 KB BIOS budget. Found on the way: OVMF puts its own data over the kernel's address (so the file is
  read to free pages and copied after `ExitBootServices`), its ACPI NVS block lies at 8 MB, a FAT32 volume under 33 MB is refused by the firmware (the ESP is FAT16), and QEMU's xHCI sits behind a
  64-bit BAR above 4 GB (the kernel maps such registers into an MMIO window at 0x40000000, `pg_map_mmio()`). Shared code: `include/kernel/cpu.h` collects the CPU instructions the portable code used
  (`rdtsc`, `cpuid`, `rdrand`, `sti`), `MW_RAM_BASE` and `MW_BIOS_RAMKB` / `MW_BIOS_VBE` name the fixed addresses (0 on a PC), `include/kernel/bootinfo.h` is the loader's full report, and `u64` is a kernel type.
  Not done: BIOS boot of the 64-bit kernel, 32-bit UEFI (IA32), VGA modes other than the one the firmware gives, real hardware.

* **A PC name, and a prompt that says who and where you are** (1.1-alpha-15-r). The first-run setup's account page now has a PC name box above the user name (default `MiniWin-PC`,
  1 to 16 letters, digits, `-` or `_`; kept as `host=` in `/etc/SYSTEM.CFG`, `MiniWin` when absent). MiniShell's prompt is `user@pc:directory$` (`#` for root) --
  `guest@Home-PC:/mnt$` -- with `user@pc` in green, the colon and the sign in white and the directory in blue, in the input line and in the echoed lines of the scrollback.
  A long directory keeps its end. `tools/test/run_host_prompt.sh` checks the text and the PC-name rules.
* **The build and every test run on GitHub Actions** (1.1-alpha-15-v). `.github/workflows/ci.yml` runs on every push to `main`, every pull request and on demand: the build and the
  static checks (the images are kept as an artifact), all the host test suites, the five golden-screen sets (classic, dark, files, setting, start menu) as five jobs in QEMU, and the
  end-to-end tests (USB storage on xHCI, EHCI and OHCI, the live ISO, MiniWeb against the test web server including the hostile responses of issue #1), plus one job that only collects
  screenshots of the multi-window tests for a person to look at. `tools/ci/setup.sh` installs the tools on a clean Ubuntu 24.04 (so a job can be repeated by hand),
  `tools/ci/retry.sh` repeats a QEMU test once, and `tools/ci/http_smoke.sh` is the web test. Setting this up showed one thing: `check_headers.sh` needs `generated/include/compat_rt_blob.h`,
  which the build makes and git does not track, so in a clean checkout it can only run after the build. The state of the latest run is on the repository's Actions tab.
  Running every one of those tests again, for the first time since 15-q for some of them, found three things, fixed here: (1) **a crash**: with MiniFiles closed, any mouse release over where its
  toolbar button 0 would be (the Settings icon, for one) ran that button -- the per-window state of 15-s starts as zeros, and 0 meant "button 0 is pressed" -- and wrote through the list that a closed
  window no longer has; `files_release()` now does nothing when MiniFiles is closed, the state starts at -1, and `fx_refresh_all()` only touches open windows (the Settings golden test caught it);
  (2) the live-disc test (`qemu_iso.sh`) still expected the installed disk to boot to the desktop, but since the first-run setup of 1.1-alpha-14 it starts the setup, which the test now checks;
  (3) the Settings golden set has a live clock in the screen-saver preview of the Display page, so `ui_diff.py` can now ignore a rectangle in one scene (`ignore.txt` in the golden directory).
* **MiniWeb can be opened up to four times** (1.1-alpha-15-u). The web engine is one set of state -- the static variables of `src/web/*` and `src/apps/web/*` (the linker now gathers
  them into one block, `.webstate`, about 77 KB) and its memory region (`MW_RD_BASE ..`, about 2.6 MB: DOM, style rules, display list) -- so only ONE MiniWeb window, the owner, keeps its
  state where the engine works on it. Raising another MiniWeb window swaps (`apps/webctx.c`, `web_activate()`): the owner's state is copied to pages taken from the page allocator
  (about 2.7 MB per window, from opening to closing) and the other's is copied in. The two things the page also draws from, and which are the network's rather than the window's -- the
  HTTP / HTTPS / DNS client states and the response buffer -- are put to rest on every swap, except the small part that says WHY a load failed (`Could not connect`, `No such host`,
  the TLS error), which each window keeps. A window that does not own the engine shows a picture of itself taken when it stopped being the owner (and is not alive: no loading, no
  scripts); raising it (a click, the task bar, a right click) brings it back as it was. A load that is still running when another window is raised is stopped. Closing the owner hands the
  engine to another open window. Window ids: Notepad 0..3, Settings 4, MiniWeb 5..8, MiniShell 9..12, MiniFiles 13..16, programs 17..20. `tools/test/qemu_web.sh` opens four, refuses
  the fifth, loads a different page in two of them and switches back and forth, closes the owner, and ends with `mem`.
* **Three bugs reported as issues #1, #2 and #3 are fixed** (1.1-alpha-15-t), all of them in code that reads what a web server sends. (1) `httpresp.c`: a chunk size near
  0xFFFFFFFF made the next-chunk offset wrap around to the same place, so `hr_feed()` never returned (the kernel is not preemptible: the whole system froze), and
  `hr_finish()` could move its read cursor backwards while the write cursor ran past `HR_BUF` into the network card's receive buffers. Chunk data is now checked by
  subtraction, a truncated last chunk ends the walk, and a size of more than eight hex digits is refused instead of being cut to a different number. (2) `asn1_parse_tlv()`
  checked `pos + len > max_len`, which wraps for a four-byte length near 0xFFFFFFFF, so it answered success with `next` pointing at the element itself and the loop at the
  end of `x509_parse()` never advanced: a crafted certificate froze the handshake before the certificate was checked. It is now `len > max_len - pos`, which also makes
  every caller's `next` move forward. (3) `css.c`: a nested rule's `&` expands to the whole parent selector, but the room check reserved four parents however many `&` a
  selector had, and compared against a limit instead of the pool; a child selector with hundreds of `&` wrote kilobytes past `RD_POOL` into the rule table. The room is now
  computed from the real number of `&`, by subtraction. Host tests for all three (run_host_web, run_host_x509, run_host_engine) hang or fail on the old code and pass now.
  MiniWeb opening several times moves to 15-u (below).
* **MiniFiles can be opened up to four times** (1.1-alpha-15-s), each window with a folder, a selection and a rename of its own (the Copy / Cut clipboard is shared). What a
  window keeps is a `files_t` (`files_st[]`; the old names `fx_cwd`, `files_scroll` ... are macros for the active one, `files_idx`, as MiniShell's `term_*`), and its folder tree,
  remembered open folders and list (about 18 KB) are on the heap from opening to closing. A change on disk refreshes every open window. To make room for the extra window ids the
  scroll-bar owner ids were laid out again: windows 0..23, the widgets 24 (list box), 25 (drop-down) and 26..29 (the four folder trees), horizontal bars 32 + id, dialogs from 64
  (`SB_MAX_TARGETS` 64); that is also what MiniWeb will need. `tools/test/qemu_files.sh` opens four, refuses the fifth, and closes and reopens windows.
* **A new source tree** (`src/`, build inputs in `include/ config/ linker/ generated/`): one folder per layer -- `arch/i386` (boot, CPU, interrupts, paging,
  ring 3), `platform/pc`, `kernel`, `mm`, `drivers`, `fs`, `net`, `security`, `gfx`, `web`, `ui`, `apps`, `lib` and `init` -- instead of the flat `kernel/` folder.
  Every file is described in `docs/en/dev/SOURCE-MAP.md` (generated by `tools/gen_source_map.py`).
* **The kernel is no longer one translation unit.** Every module is a header (types, macros, `extern` declarations, prototypes, tiny `static inline` helpers) plus a `.c`
  of the same name: 145 `.c` files, each compiled on its own and linked by `build.sh`. `tools/split_modules.py` (libclang) did the mechanical part. `src/init/main.c` is
  only `kmain()`; the boot is `init/early.c` and `init/init.c`. Nothing depends on include order any more, and `tools/test/check_headers.sh` proves that every header
  compiles on its own. Compared screen by screen with the build from before the split, the classic theme, Files, Start menu and Settings screens are pixel-identical.
* **A Rust half** (`Cargo.toml`, crate `mwrs` = 1.1.0-15, `#![no_std]`, no `alloc`): the scheduler (`sched.rs`, `ffi.rs`), the page-frame manager (`src/mm/pmm/`), a bitmap library and the panic
  handler. `include/kernel/rust.h` is the one place where C and Rust meet (`mwrs_*` implemented in Rust, `mw_rust_*` in C); `tools/test/check_rust_abi.py` compares it with
  both sides on every build, and `tools/test/run_host_rust.sh` adds `cargo test --lib`.
* **Page frames are managed in Rust, and every page has an owner** (1.1-alpha-15-n). Which 4 KB pages of the managed range (`0xA00000` up to the end of RAM) are taken used to be a
  bitmap handled by `mm.c`; it is now `src/mm/pmm/` (`pmm.rs`, `ffi.rs`), built on the bitmap library, called through seven `mwrs_pmm_*` functions of `rust.h`. Next to the bitmap sits an
  owner map (one byte per page) in the same first pages of the range, so the manager still costs no `.bss`. An owner is the kernel (0) or a program window (1 to 4, `PW_OWNER()`); the
  pages of a program's address space, stack, window surface and heap blocks are charged to its window. Pages can only be given back by their owner: a program window's by that window,
  the kernel's by the kernel; any other free is refused and counted (`foreign_frees`), the groundwork for a memory limit per program. `mem` shows the largest free run and who holds
  how much, `ps` has a MEM column (KB), and `mm_check()` also has the frame manager recount its tables. `Bitmap` became `Bits<T>` (an array, or a view of memory that is not ours).
  The page-frame code has 16 Rust unit tests (the frame manager and the bitmap) and the host memory test now links the Rust crate (owners, damage to the tables, pointers whose page number would wrap 32 bits).
* **MiniShell can be open four times** (1.1-alpha-15-q). It was one window with its state in globals; now everything a shell keeps (scrollback, input line, login, the YES of
  an install, its current directory) is a `term_t`, there are `TERM_MAX` = 4 of them with a window each (`term_wins[]`, window ids `WIN_ID_TERMINAL` + 0 to 3), and the old names
  (`term_win`, `term_scroll_off`, `term_is_root` ...) mean the *active* one, `term_sel`, the way `pw` means a program window. A window that is only looked at for a moment (drawing it,
  its scroll bar, an install's progress line) is selected with `term_push()` and given back with `term_pop()`, so the active one is always the one the user is working in. Every
  open of MiniShell is a new window (the oldest closed slot); a closed window's session and scrollback are gone. A command runs with its shell's directory (`vfs_cwd` is loaded
  from it and stored back); an `os-inst` and a `part` confirmation answer only in the shell that asked; the install's progress goes to the shell that started it. Window ids moved
  (the Files window and the program windows come after the four shells), which meant a check of the scroll-bar owner ids: a program window's id can now equal a widget's, so
  input.c does not ask the scroll bars about program windows. MiniFiles, MiniWeb and Notepad: Notepad could always be opened several times; MiniFiles became several in 15-s and MiniWeb in 15-u (only the active one is alive).
* **Codenames** (1.1-alpha-15-p). A release series has a star for a name now: 1.1-alpha is *Proxima Centauri*, 1.1-beta to 1.1 will be *Orkaria*, 1.2-alpha *Noquisi*
  (the plan, and why, is in the roadmap). `MW_CODENAME` in `version.h` is shown by MiniShell's `ver` and `fetch`; `check_version.sh` wants the README to say the same.
* **A program can say how many copies of it may run** (1.1-alpha-15-p). Programs could always be started more than once (as many as there are free program windows,
  4 in all); now the SDK can forbid it: `/* @mwp instances: single */` in the source, or `build_mwp.sh --single` / `mwp_pack.py --single`, sets trailer flag 16
  (`MWP_FLAG_SINGLE`, which the trailer parser accepts now), and starting such a program a second time brings the running window to the front instead and says why.
  `sdk/examples/r3bench.c` is the first user (two benchmarks at once would spoil each other's numbers). Kernels before this one take a trailer with the flag as
  damaged. The Setting window stays a single window.
* **What a ring-3 call costs, measured** (1.1-alpha-15-o). `sdk/examples/r3bench.c` times `int 0x80` with `rdtsc` in short batches (the smallest batch counts, so a
  timer interrupt in the middle does not count) and `tools/test/qemu_r3bench.sh` runs it in QEMU with `-icount`, where the answer is a number of guest instructions that
  is the same every run. An empty call is 57 instructions all told (the program's stub, `pushal`, the segment registers, the dispatcher, `iret`), a call with one checked
  output buffer 169, one with a checked string of 24 letters 560 -- and `MEM_ALLOC` plus `MEM_FREE` of 64 bytes was 42,009, nearly all of it zeroing two pages one byte at a
  time. Pages are now filled and copied with `rep stosl` / `rep movsl` (`mm_zero()`, `mm_copy()`): the same pair is 3,104. Starting a program zeroes about 130 KB (its
  stack and slot), so it gains the same way. The entry path itself was left alone: at 57 instructions a program that makes a few hundred calls per frame spends some 20,000
  instructions a frame in it, against the millions a desktop frame costs (an estimate -- the frame was not measured), and `sysenter` would change the program ABI for that. On real
  hardware the segment loads and `iret` cost more than their instruction count, which neither QEMU mode here can show.
* **A preemptive scheduler.** The PIT ticks at 1 kHz (IRQ 0); four priority levels, round-robin inside a level, a 5-tick quantum, demotion for tasks that always use their
  whole slice, aging, sleeping and blocking. Every program window is a task, so a ring-3 program that never calls the system (`sdk/examples/spin.c`, installed as
  SPIN.MWP) no longer freezes the desktop. MiniShell's `ps` lists the tasks. The kernel itself is not preempted, and there are no locks yet.
* **USB mass storage (xHCI, EHCI and OHCI).** A USB stick, card reader or disk on an xHCI, EHCI or OHCI controller is `usb1`, `usb2`, ... (up to four) and works like any disk:
  `part list`, `part format usb100`, `part mount`, `part check`, `cp`, `ls`, Files; `lsusb` lists it as `storage`; plugging and unplugging while running is noticed.
  New `src/drivers/bus/usb/msc.c` speaks Bulk-Only SCSI (INQUIRY, TEST UNIT READY, READ CAPACITY, READ(10), WRITE(10)) with stall and reset recovery and an
  8-sector read window as its cache; the xHCI bulk transfers that were begun earlier are connected. EHCI (1.1-alpha-15-j) got bulk transfers too: one shared bulk
  queue head stays in the asynchronous ring behind the control one, a transfer is one qTD (it reaches five pages, so any buffer up to 16 KB fits, aligned or
  not), and the data toggle of each endpoint is counted in software. OHCI (1.1-alpha-15-k) got them as well: one bulk ED stays on the bulk list and is skipped while
  idle, a transfer is one TD of at most 4096 bytes (a TD may cross only one page boundary, and 4096 bytes starting anywhere do exactly that) with the data toggle written
  out in the TD. 512-byte sectors up to 2 TB only. Tested on QEMU (`-device qemu-xhci`, `-device usb-ehci` and `-device pci-ohci`, each with `-device usb-storage`, by `tools/test/qemu_usb_storage.sh [xhci|ehci|ohci]`),
  by `tools/test/run_host_msc.sh` (49 checks against a fake device, five deliberate bugs in the driver are all caught) by `tools/test/run_host_ehci.sh` (107 checks
  against a fake EHCI controller that runs the queue heads and qTDs and a fake device that enforces the data toggle, which QEMU never checks; twelve deliberate bugs are all caught)
  and by `tools/test/run_host_ohci.sh` (99 checks against a fake OHCI controller and the same fake device, fifteen deliberate bugs are all caught).
* **UHCI host controller (keyboards, mice and tablets).** New `src/drivers/bus/usb/uhci.c`: Intel UHCI (PCI 0C:03, prog-if 0x00; VMware's "USB 1.1", the PIIX and ICH chipsets, and the
  companion that EHCI hands low- and full-speed devices to), driven through its I/O ports. A frame list of 1024 entries all lead to one chain of four interrupt queue heads and the control
  queue head; every frame a keyboard, mouse or tablet is offered an IN token. A control transfer is built and submitted stage by stage and its TDs' own status bits are polled, so nothing depends on
  what a controller does to the queue head after a short packet. Low-speed devices work (the LS bit), hot-plugging is noticed. A stick on UHCI is recognised and refused ("mass storage on uhci is
  not supported yet"): that is 1.1-alpha-16. Tested on QEMU (`-device piix3-usb-uhci` with `usb-kbd`, `usb-mouse`, `usb-tablet`, the PS/2 controller removed) and by `tools/test/run_host_uhci.sh`
  (100 checks against a fake UHCI controller and the toggle-enforcing fake device, seventeen deliberate bugs are all caught).
* **Fix: every USB keyboard typed each key twice.** Since the PIT became the 1 kHz scheduler tick, `usb_now_ms()` returns `mw_irq_ticks`, but `hid.c` still started the key-repeat timer from a variable that no
  longer moved, so the first repeat fired at once. The timer now starts from `usb_now_ms()`. New `tools/test/run_host_hid.sh` (11 checks; with the old line put back, 9 fail).
* **Fix: an OHCI tablet next to another USB device was not found.** On QEMU's OHCI a `usb-tablet` together with a keyboard, a mouse or a stick never came up (alone it did). QEMU's SeaBIOS
  enumerates USB at boot and powers down a port whose device it cannot use (it has no use for a tablet), and QEMU's OHCI does not report the device as connected again when the port is powered
  up. `ohci_init()` now puts the controller into the USBRESET state for 50 ms before it goes operational -- the bus reset the specification asks for, which clears whatever firmware left on
  the ports -- and the tablet is found. `run_host_ohci.sh` checks the reset (100 checks now; with the step removed one fails).
* **Tests.** All 20 host suites build against the modules again (a test `#include`s the module's `.c`; `tools/test/run_host_all.sh` runs them). `ui_diff.py` fails when a
  run produced no screenshots (a broken build used to look like a pass), and the five golden sets were recorded again for SPIN.MWP and the new version line.
* **Fixed while splitting:** a `THEME=dark` build mixed classic colours into 40 files, and alignment attributes on the e1000 rings, the double-fault stack and the USB
  DMA buffers had been lost.

## MiniWin 1.1-alpha-14 (2026-11)

* **Dialogs are windows** (new `kernel/ui/dialog.h`; `ui/window.h`, `apps/notepad/windows.h`, `ui/taskbar.h`, `ui/resize.h`, `ui/compose.h`, `ui/input.h`,
  `apps/setting_display.h`, `setting_font.h`, `setting_addfont.h`, `apps/web/view.h` touched; docs/en/dev/DIALOGS.md): Notepad's "Save changes?", Save As and
  Keys/About boxes, MiniWeb's About box, and Display Properties' "Keep this screen size?" / restart question, the Fonts folder's "very small font" question and
  Add Fonts are no longer drawn inside their owner and no longer swallow the mouse. Each is a window of its own: drag it by the title bar, `_ [] X`, its place in
  the z-order and a button on the task bar. While a question is open its owner is disabled (a click on it brings the question forward; keys go to the
  question); every other window stays usable. "Keep this screen size?" has no owner and keeps counting down.
* **Documentation in two languages**: the English docs moved from `docs/{dev,project,user}` to `docs/en/{dev,project,user}` (the docs index is now
  `docs/en/README.md`; `docs/logo/` stays); the Korean ones live in `docs/ko/` (index, getting started and FAQ so far; the rest link to the English page) and in
  the new `README_ko.md`, the Korean counterpart of `README.md`, which stays English. `tools/test/check_docs.py` also checks `README_ko.md`,
  `tools/test/check_version.sh` also wants its `현재 버전:` line, and `tools/gen_source_map.py` writes `docs/en/dev/SOURCE-MAP.md`.
* **The stock image is 1440 KB** (2880 sectors, was 1344 KB / 2688): the root volume grew from 315 to 507 sectors (`MW_ROOTFS_STOCK_SECTORS`, `ST_INSTALL_SECTORS`), because
  the licence texts and the SDK examples had filled it; it is still exactly one 1.44 MB floppy. An installation target now needs 1440 KB.
* **SDK 3.0** (`sdk/`, `kernel/fs.h`, `kernel/mwp.h`; test `tools/test/run_host_sdk_libc.sh`): a program may be **60 KB** (`PROG_MAX_BYTES` = the loader's
  whole slot, was 32 KB; the kernel checks at build time that it never outgrows the slot). `mw_libc.h` gains a **heap** (`mw_malloc`/`mw_free`/`mw_realloc`/
  `mw_calloc`, or a handle of your own with `mw_heap_new`: one block from `sys.mem_alloc` cut into pieces, first fit, neighbours merge, double free caught),
  `mw_rand`/`mw_srand`/`mw_rand_range`, `mw_strtol`, `mw_qsort` (heap sort) and `mw_bsearch`, `mw_memchr`, `mw_strrchr`; `miniwin.h` gains `MW_KEY_UP/DOWN/LEFT/RIGHT`.
  Two bigger examples, **`tetris.c`** and **`mines.c`** (Minesweeper), are installed as TETRIS.MWP and MINES.MWP.
* **HTTP/3 over QUIC** (new `kernel/quic.h`, `kernel/h3.h`; `kernel/tls.h`, `https.h`, `httpresp.h`, `udp.h`, `memmap.h` and the web app touched;
  tests `tools/test/run_host_quic.sh`, `host_quic_test.c`, `quic_server.py`, `tools/gen_huffman.py`):
  * **The secure connection is the same TLS 1.3 as for HTTPS**, run in a "QUIC mode" (`tls_conn.quic`): its handshake messages travel in QUIC
    CRYPTO frames, the handshake/application secrets become the packet-protection keys, and the certificate chain, CertificateVerify, Finished,
    trusted roots and hostname check are the *same code* that protects HTTPS. A QUIC ClientHello offers TLS 1.3 and `TLS_AES_128_GCM_SHA256` only,
    ALPN `h3` and the `quic_transport_parameters` extension; a server that picks another version or suite, no ALPN `h3`, no / malformed transport
    parameters, or whose `original_destination_connection_id` / `initial_source_connection_id` do not match what we saw on the wire (RFC 9000 7.3)
    is refused, and TLS KeyUpdate (forbidden in QUIC) is an error.
  * **`quic.h`** is a QUIC v1 client: Initial / Handshake / 1-RTT packet protection (AES-128-GCM, AES-128 header protection), the three packet
    number spaces, coalesced packets, ACK generation and processing, PTO retransmission with backoff, CRYPTO and STREAM reassembly (out-of-order,
    duplicates, a packet whose data cannot be kept is *not* acknowledged), stream and connection flow-control limits, PATH_CHALLENGE answers,
    peer-initiated key updates, and CONNECTION_CLOSE both ways. Checked against the RFC 9001 Appendix A key and header-protection vectors.
  * **`h3.h`** is HTTP/3 + QPACK: control stream with SETTINGS (`QPACK_MAX_TABLE_CAPACITY = 0`, so no dynamic table and no encoder/decoder
    streams), a GET or POST on one request stream, Huffman decoding (table generated from and verified against libnghttp2), informational (1xx)
    responses skipped, frame-order and stream-type rules enforced. The response is handed to `httpresp.h` as an HTTP/1.1-shaped message, so
    redirects, Content-Type and the size limits behave identically on either transport.
  * **How a page gets onto HTTP/3**: like a browser, via `Alt-Svc`. An HTTPS response with `alt-svc: h3=":443"` makes its host eligible and the next
    load of it goes over QUIC; if QUIC fails before any response byte (UDP blocked, no QUIC server, Retry/Version Negotiation) the host is marked
    bad for the session and the same load restarts over TLS/TCP at once (no answer from the server at all is given up after 4 s). Typing
    `h3://host/path` forces QUIC and shows the failure instead of falling back; the status line says `Done. (HTTP/3 over QUIC)`.
  * **Not done** (each fails cleanly, none misbehaves): Retry and Version Negotiation, 0-RTT / resumption, connection migration, congestion control
    and pacing (the client sends a few hundred bytes; the server's sender is the one that needs it), ECN, QPACK dynamic table, server push,
    more than one request per connection, IPv6. Timers are 1 s coarse (the RTC is the only seconds clock).
  * **Testing**: `tools/test/run_host_quic.sh` runs the kernel's own `quic.h`/`h3.h`/`tls.h` against `quic_server.py` -- an independent QUIC +
    TLS 1.3 + HTTP/3 server written from the RFCs on the `cryptography` package -- over loopback UDP: GET with ECDSA and RSA certificates, a
    150 KB body, redirect, POST, Huffman headers, Alt-Svc, lost datagrams in both directions, HelloRetryRequest, a server key update, and the
    refusals (untrusted CA, wrong ALPN, wrong connection-ID parameters, no parameters, Retry, Version Negotiation, nothing answering): 20 checks.
    **Not tested here**: a real server on the internet and a QEMU boot -- this sandbox has neither a network nor `nasm`/QEMU. The kernel does
    compile and link with the real flags (packed size 381,542 of the 524,288-byte budget; `.bss` +19 KB).
  * A race found by the test and fixed: the certificate date check used the time of the last `quic_poll()`, which is 0 if the server's
    answer arrives before the first poll.
  * `host_tls13_test.c` hard-coded its clock to 2026-11-07 12:00, which made every certificate the script had just generated "not yet
    valid" once the day moved on (16 spurious failures); it now follows the real clock.

* **TLS 1.3 fixes** (`kernel/tls.h`, tests in `tools/test/host_tls13_test.c` / `run_host_tls13.sh`):
  * **HelloRetryRequest** is implemented. The ClientHello offers P-256 and P-384 but sent only an x25519 share, so any server that prefers or
    only has one of them answered with an HRR and the connection died (`HelloRetryRequest ... not supported`). Now the transcript is restarted
    from `message_hash(ClientHello1)`, the second ClientHello carries the requested share (x25519 / P-256 / P-384) and the server's cookie, and
    the key schedule takes the P-256 / P-384 shared secret. The HRR is validated (one per connection, a group we offered and did not already
    send, a changed ServerHello suite is refused, cookie <= 255 bytes).
  * **A TLS 1.3 server's compatibility ChangeCipherSpec after an HRR** was read as TLS 1.2's and switched on a cipher with no keys; the next
    (plaintext) ServerHello then "failed authentication". A CCS now only counts after a ServerHello chose 1.2.
  * **Downgrade protection** (RFC 8446 4.1.3): a 1.2 ServerHello carrying the `DOWNGRD` sentinel is refused.
  * **A second ServerHello** during a 1.3 handshake fell through to the 1.2 state machine and re-ran the ServerHello handler; it is now an
    unexpected message in both versions.
  * **KeyUpdate**: `request_update` must be 0 or 1 and the message exactly one byte; our direction is only rekeyed if the answer was really
    sent (a refused send left the two sides on different keys); the message is no longer folded into the transcript.
  * **Alerts**: in TLS 1.3 every alert except close_notify and user_canceled is fatal whatever its level byte says.
  * **record_overflow**: a TLS 1.3 record with more than 2^14 bytes of content is refused.
  * Tests: 6 HRR cases, 3 KeyUpdate cases (against `openssl s_server`, both `update_requested` and `update_not_requested`), and unit checks on
    crafted input; each fix was checked by reverting it and watching a test fail. `tools/test/*.sh` need the executable bit (a zip drops it).
* **Date/Time Properties** (`kernel/apps/setting_dt.h`): the Control Panel's Date/Time page is a Windows 95 style property sheet -- tabs
  (Date & Time, Time Zone), a month calendar, an analog clock, OK / Cancel / Apply. The zone and the 12/24-hour choice are edited on a
  copy and applied by Apply / OK. The date and time are only shown (the CMOS clock is not written yet).
* **Start menu folders** (`kernel/ui/startmenu.h`, `kernel/apps/startmenu_add.h`): a *Programs* row with flyouts that list `/start`
  (folders two deep, `NAME.LNK` shortcuts), and an *Add...* wizard with a "Select Program Folder" tree and New Folder...
* **The author's JavaScript / CSS / HTML work merged** (`kernel/js.h`, `kernel/js_dom.h`, and changes to `css.h`, `layout.h`, `render.h`,
  `dom.h`, `apps/web/*`; new tests `tools/test/run_host_js.sh`, `host_js_test.c`, `host_js_dom_test.c`): a three-way merge against alpha-13,
  one conflict (two lines in `kernel.c`, both kept). The merged kernel no longer fitted the 512 KB the boot loader reads (14 KB over, 1 KB of
  `.bss` headroom), which led to the next item.
* **The font pack** (`kernel/fontpack.h`, `tools/gen_font_pack.py`, `tools/install_fontpack.py`, `third_party/galmuri-font/fontpack-*.bin`):
  the Hangul table of Galmuri11 (62,755 bytes, compressed) left the kernel image and became face 0 of a FONT PACK in the system area of the
  disk image; `fontpack_boot()` loads and verifies it right after the heap is up. The kernel is now 476,884 bytes with 62 KB of `.bss`
  headroom. The pack has room for more faces: `fontpack-full.bin` (Galmuri11, 7, 9, 14, 11 Bold, for the ISO) is built and installed, but
  only face 0 is used so far. **The disk layout changed**: icon catalog LBA 1029-1732, font pack 1733-2372 (`MW_FONT_LBA`, 640 sectors),
  root volume from LBA 2373 (`MW_ROOTFS_LBA`); the image is 2688 sectors (1344 KB); the minimal floppy image carries the Galmuri11-only pack.
* **Windows no longer draw outside themselves** and **menu bars never get cut off**: a clip rectangle for the back buffer
  (`bb_clip_set` / `bb_clip_off`, used by Setting and MiniFiles), and a minimum width for every window with a menu bar (`mb_bar_min_w`).
  **Windows are kept on the screen** (`win_fit_screen`), and **the screen size is a run-time value** (`vga_w`, `vga_h`; the boot loader reads
  the size from byte 440 of the boot sector: 1 = 320x200, otherwise 640x480).
* **A Windows 95 style task bar** (`kernel/ui/taskbar.h`, `kernel/ui/input.h`): every open window has a button (icon and title, no minimise /
  restore / close glyphs); the button of the window in front is pressed (sunken, dithered). Clicking the pressed button minimizes its window,
  clicking the button of a minimized window restores it, clicking the button of a window that is behind another brings it to the front and the
  pressed look moves with it. (The UI goldens have to be re-recorded for it.)
* Tests: `tools/test/ui_golden_startmenu.sh` (new); the Control Panel golden follows the property sheet; the host and QEMU tests follow the new
  layout (`2373` for the root volume); `host_lz_test` reads the pack. All host suites (11), the four golden sets, `qemu_iso` (10), `osinst` (6),
  `power` (3), `paging` (6) and `storage` (27) pass.

## MiniWin 1.1-alpha-13 (2026-10)

* **A live ISO** (`build/os-image.iso`, made by `tools/mkiso.py`, never over 5 MB -- the build refuses). Boot it in a VM or on a CD and
  MiniWin runs from a RAM copy of the disc image (`[LIVE] running from RAM` on the serial port). The boot image is an El Torito
  "hard disk" image (media 4) whose partition entry ends on the last head and sector of the last cylinder: BIOSes take the emulated
  disk's geometry straight from that entry (a first try with the true CHS of the last sector gave a 96-sector disk and the kernel read
  failed with `MW-B03`). The image carries a LIVE stamp in its boot sector; `kernel/live.h` reads it.
* **The INSTALL window** (`kernel/apps/installer.h`): on a live disc an INSTALL icon sits in the bottom right corner of the desktop;
  double-click it. Step 1 lists the disks and partitions the installer accepts (the others are greyed with the reason), step 2 says what
  will be erased and wants `YES` typed, step 3 writes and reads back with a progress bar, step 4 says what happened to the boot sector
  and offers Restart. It is a program-in-a-window run by `apps/progwin.h` (new `pw_launch_fn()` starts a kernel function instead of a
  `.MWP`), so the title bar, task bar button, minimise / maximise and close come for free. It drives the same engine as the terminal's
  `os-inst <id> i386` (`kernel/os_inst.h`); `inst_gui_owns` keeps the terminal's poll off a job the window owns, and a window closed
  half-way leaves the job to the poll. A disk MiniWin was installed on is not a live disc (the LIVE stamp and the ISO's partition
  entry are not copied), so it has no INSTALL icon.
* **Two images.** The `.img` is the minimal system and fits a 1.44 MB floppy (`build/os-image-floppy.img`: kernel, icon catalog, an empty
  `/progs`); the `.iso` is the full system (GREETER, the SDK examples, the installer). `tools/install_all.sh` builds both;
  `tools/test/qemu_iso.sh` boots the ISO, installs from it (terminal and window) and boots the result.
* **Settings became the Control Panel**, Windows 95 style: a 3 x 3 grid of icons (Date/Time, Display, Keyboard, Mouse, Power, Regional
  Settings, Sounds, System, Text), double-click or Enter opens a page, a Back button, File / View / Help menus, a status line, and the
  grid re-flows (with a scroll bar) when the window is narrow.
* **A new icon bundle** (75 icons, `third_party/icon-bundle`): `tools/icon_sets/{lite,full}.txt` and `install_icons.py --set lite|full`;
  folders, MiniFiles' Copy / Cut / Paste, the Start button's logo, Paint's icon. The 16 x 16 icon cache lives on the heap (48 slots).
* **Kerning almost everywhere in the UI** (`font_width_k()` / `font_draw_k()`): task bar, icon names, title bars, buttons, MiniFiles'
  status line and truncation (by pixels), the browser's status line. MiniShell, Notepad's editor, the browser body, input fields and the
  SDK's `draw_string` keep the fixed cell.
* **Terminal accounts**: the first run asks for a root password twice (shown as stars); afterwards the prompt is `~#`; closing and
  re-opening the window gives a plain user (`~$`), `root` promotes, `user` goes back. The password is kept as 16 bytes of salt +
  SHA-256 x 1000 in `/sys/ROOT.PWD`. There is no privilege difference yet.
* **More `.bss` room**: Notepad's documents (33 KB), MiniFiles' rows (11 KB) and the TLS connection (14 KB) moved to the heap
  (`sys/boot.h boot_heap_init()`).
* Tests: `tools/test/qemu_iso.sh` (new); the host tests follow the TLS connection's move to the heap and an installed disk's cleared
  LIVE stamp; `kernel/cursor_data.h` regenerated.

## MiniWin 1.1-alpha-12 (2026-10)

* **MiniShell follows its window.** The shell was a fixed 40 x 14 grid painted in the top-left corner of whatever window it lived in:
  maximised, it left a sea of black; shrunk, the text ran past the frame. Now the rows and columns shown come from the window's size,
  prose (`?`, `cat`, wrapped messages) re-flows to the current width (never narrower than 40 columns), and the scrollback holds lines up
  to 128 columns (it lives on the heap now: 256 rows x 129 bytes, allocated by the first line printed). Eleven fixed messages that used
  to be cut off at 40 columns (the `run` line of `?` lost its `-f: full screen`) now wrap instead. The input line shows its END when
  it is longer than the field, and may be 120 characters.
* **Horizontal scroll bars** (`kernel/ui/scrollbar.h`): the scroll-bar widget lies down. A window whose content is wider than it shows
  gets a bar under the content instead of drawing past its frame: MiniShell (columns) and Settings (see below) use it. Owner ids
  `SB_H_BASE + window id`; `sb_register_h()`; `sb_drag` takes both coordinates.
* **MiniFiles: the disks live in `/mnt`.** The separate Disks view is gone; `/mnt` lists the disks and their partitions (with `MOUNTED`
  / `RUNNING` notes) next to the folder tree. A new **Mount** / **Unmount** pair joins **Install** on the tool bar (and the Tools menu)
  while `/mnt` is open; double-clicking a partition mounts it if needed and opens `/mnt/<id>`. View > Disks goes to `/mnt`, View >
  Folders to `/`. Tool-bar buttons that do not fit a narrow window are left out (every action is also in a menu).
* **Settings grows from three pages to nine**: Language, IME, Time Zone, **Display** (12/24-hour clock; desktop colour presets, captions
  follow the background), **Mouse** (pointer speed slow/normal/fast/faster with the remainder carried over, double-click time),
  **Sound** (programs' beep on/off), **Text** (kerning), **About** (version, CPU, memory, screen), **Power** (restart / shut down,
  armed by a first click). The window is 420 x 200 by default; when it is too small the sidebar and the content get scroll bars.
  Nothing is saved across a reboot yet.
* **Kerning** (`kernel/font.h`): UI text (`ko_draw_mixed_string` / `ko_string_width`: menus, buttons, labels, status line) is set with the
  letters' real ink widths and with pairs such as AV, To, LT, PA tucked together. No table: the advance is each glyph's ink width + 1
  empty column, and a pair slides together until the tightest pixel row (looking one row up and down too) keeps one empty column (two next
  to a `.` `,` `:` `i` `l`, which get a column of space on both sides), by at most 2 px. Hangul, the shell, Notepad and every fixed grid
  keep the fixed cell. On by default; Settings > Text turns it off.
* **Fix: `off` did not power the machine off** (a 1.1-alpha-11 regression, found by `tools/test/qemu_power.py`): `acpi_poweroff()` read the
  BIOS data area at 0x40E straight, and since alpha-11 page 0 is not present, so the read faulted. The page is now opened for that one read.
* Internals: `desktop_bg` / `desktop_fg`, `double_click_window`, `mouse_speed`, `clock_24h`, `sound_enabled` and `font_kerning` are now
  variables instead of constants.

## MiniWin 1.1-alpha-11 (2026-10)

* **Programs run in a window.** `run NAME.MWP` in MiniShell, a double-click on a program's desktop icon, and opening one in MiniFiles
  now start it in an ordinary window (title bar with the program's icon, minimise, maximise, close, drag, resize, taskbar button)
  instead of taking over the screen; `run -f NAME.MWP` still gives it the whole screen. The desktop, the other windows, the
  network and the mouse keep working while it runs, and a program written for the full screen runs in the window **unchanged**.
  (`kernel/apps/progwin.h`, `kernel/coro.h`.)
  * How: the program runs as a **coroutine** on its own 128 KB stack and hands the CPU back at `sys.present()`, at `sys.key_poll()`
    (when no key is waiting, or after a few polls in a row) and at `sys.sleep_ms()`; the main loop resumes it once per pass. It draws
    into a private 640x480 surface (the `backbuf` pointer is swapped while it runs, so no drawing code changed), which the window
    shows; `sys.screen_w/screen_h` are the window's client size and follow a resize. Keys go to it while its window is in front; the
    pointer arrives in window coordinates; closing the window stops the program on the spot and frees its stack, surface and memory.
  * Limits: **one program window at a time** (all programs are linked for one load address), cooperative (a program that never calls
    present/key_poll/sleep_ms freezes the OS), still ring 0 with no memory protection. These are exactly what ring 3 and paging lift.
* **MWP API version 3**: `run_flags` (`mw_windowed()` in `miniwin.h`) and `set_title`. The three SDK examples draw only their inside
  when windowed and adapt to the window's size.
* Programs' `mem_alloc` tables are per run (a window's blocks are freed when it closes); `mwp_load()` split out of `mwp_run()`.
* `mem` shows the free pages in exact KB (a leak check: run a program, close it, `mem` again).
* **Paging** (`kernel/paging.h`): the CPU runs with an identity-mapped page table. Page 0 is not present, the kernel's code and constants
  are read-only, and guard pages sit under the kernel stack and every program window's stack. A CPU exception inside a program in a
  window (null pointer, write into the kernel's code, stack overflow, divide by zero, invalid instruction) **stops that program only**:
  its window closes and the status line says what happened; a stack overflow is caught through a double-fault **task gate** with its own
  stack. The error screen shows the address of a page fault. `mem` shows the paging state. `sdk/examples/crash.c` and
  `tools/test/qemu_paging.sh` provoke and check all six. Still ring 0 and supervisor-only pages: a program can write the kernel's data.
* **Notepad has File, Edit and Help** (`kernel/apps/notepad/menus.h`; the menu bar is the shared `ui/menubar.h`): New/Save/Save As/Close;
  Undo, Cut, Copy, Paste, Delete, Select All, Time/Date; Help > Keys / About. Ctrl+Z/X/C/V/A. Selection is all-or-nothing (Notepad types at the
  end of the text). A new OS **clipboard** (`kernel/clipboard.h`) is shared with programs.
* **Programs can carry their own icon**: `tools/mwp_pack.py` appends a trailer (icon 16/32 from a PNG, title, minimum ABI) to a `.mwp`
  (`kernel/mwp_trailer.h` validates it, `kernel/mwp_meta.h` caches it); the desktop, the program window's title bar and task bar and
  MiniFiles show it. `tools/build_mwp.sh` takes `NAME.png` beside `NAME.c` and `@mwp title:` / `@mwp abi:` comments. A program file may
  be up to 32 KB. Tested on 20,000 damaged files under ASan (`tools/test/run_host_mwp.sh`).
* **MWP API version 3** gained `args` (`run NAME args`), `clipboard_get/set`, `set_size`, `set_icon`, `theme_color` (programs follow the dark
  theme) and `beep`, besides `run_flags` and `set_title`.
* **SDK 2.0** (`sdk/VERSION`): `mw_libc.h` (strings, `mw_snprintf`, `mw_isqrt`, `mw_muldiv`, sine/cosine, sort), `mw_gfx.h` (lines, circles,
  gradients, aligned and wrapped text, `mw_printf`), `mw_ui.h` (an immediate-mode toolkit: buttons, check boxes, text boxes, lists, progress
  bars, message boxes, file and clipboard helpers), and the examples **MiniCalc** (a calculator: toolkit, clipboard, its own icon, `set_size`,
  `args`), `crash`, besides `hello`, `browse` and `paint`.
* **Documents have the `doc.png` icon** on the desktop (it was `docx.png`), and **new documents are named `DOC.TXT`** (`DOC (1).TXT`, ...).
* **`tools/install_all.sh --no-demos`** (or `MW_NO_DEMOS=1`) leaves GREETER and the SDK examples out of the image.
* Not done: **ring 3** (user mode, per-program address spaces), turning the built-in apps (Notepad, Settings, MiniWeb, MiniShell, MiniFiles)
  into dynamically loaded programs, and the HTML5/CSS3/JS work -- still planned (see [ROADMAP.md](ROADMAP.md)).

## MiniWin 1.1-alpha-10 (2026-10)

* **MiniFiles is an explorer now** (`kernel/apps/minifiles.h`, rewritten). A **folder tree** on the left (+/- to open and close, the
  mount points under `/mnt` with disk icons), the **contents of the selected folder** on the right in columns -- **Name, Size, Type,
  Modified** (click a header to sort) -- a **tool bar** (up, new folder, copy, cut, paste, delete, refresh, Disks), a **status bar**
  (object count or the selected file's date, size, and the volume's free space) and the menus *File Edit View Tools Help*. It reads
  the real directories of the root file system, any depth: you can make folders, **rename** (inline, like Explorer), copy and move
  files, delete, and open a document or run a program from `/docs` and `/progs`. The old DISKS tab is **View > Disks**.
  Files get a **modified time**: MWFS stores it in the inode field `gen`, unused until now, as a FAT-style packed date and time -- the
  disk layout did not change, and files written earlier show a dash.
* **Icons in more places** (`kernel/ui/icon16.h`): one shared 16x16 cache (36 icons, loaded on first use) used by MiniFiles' lists
  and tree, the **title bars** (shrunk to 12x12 with a bilinear filter), the **task bar** buttons, the **start menu** (programs, shut
  down, restart) and the **warning dialog**.
* **Notepad names new documents `DOC.TXT`** (then `DOC (1).TXT`, `DOC (2).TXT`, ...), not `NEWDOC.TXT`. For that, MWFS names may
  now contain spaces and parentheses (never a leading or trailing space), the Save As field accepts them, and **MiniShell takes
  double-quoted words** (`cat "DOC (1).TXT"`).
* **Memory manager** (`kernel/mm.h`): a page-frame allocator and a heap (`kmalloc kzalloc krealloc kfree`) over everything above
  `0x900000` (118 MB on a 128 MB machine). Double frees, frees of pointers that are not blocks, and smashed block headers are
  refused and counted; `mm_check()` walks the whole heap. New MiniShell command **`mem`** (`mem test` runs a self-check). Tested on
  the host with the address and undefined-behaviour sanitizers (`tools/test/run_host_mm.sh`, 29,647 checks). Not paging: there is
  still no memory protection.
* **A real SDK** (`sdk/`): `sdk/include/miniwin.h` and `mwp_abi.h`, `sdk/build.sh`, `sdk/install.sh`, three example programs
  (`hello`, `browse`, `paint`, installed on every image) and `sdk/README.md`. The syscall table now has **one definition**
  (`mwp_abi.h`, read by the kernel and by programs).
* **MWP API version 2** (`kernel/mwp_api2.h`): memory (`mem_alloc`/`mem_free`, released automatically when the program returns),
  files and folders (`file_size file_read file_write file_delete dir_make dir_list err_text`), time (`ticks_ms sleep_ms time_now`),
  `mouse_poll`, icons, `text_width`, `bevel`, `button`, `window_frame`, `log`, `rand32`. Version 1 programs run unchanged.
  `key_poll` now also drains the mouse: the keyboard and mouse share one controller output buffer, and a pending mouse byte used to
  make a program deaf to the keys.
* **Single-pass directory reads** (`mwfs_dir_each`, `vfs_ls_each`): listing a folder no longer rereads it once per entry.
* **Not done, moved on:** Save As in the explorer style, kerning, and the split of the UI widgets and headers into subfolders (see
  [ROADMAP.md](ROADMAP.md)). Ring 3 and windowed programs are planned for alpha-11. Nothing here was run on real hardware.

## MiniWin 1.1-alpha-9 (2026-10)

Slogan, from this version on: **Mini OS, Many Things.**

* **A real file system: MWFS** (`kernel/mwfs.h`, `kernel/vfs.h`). Directories of any depth, files that grow (up to about 8 MB), a
  free-space bitmap, a CRC-32 per file, names of up to 31 characters, any number of documents and programs -- the four-document
  and four-program limits are gone. `/` is the root volume (`/docs`, `/progs`, `/mnt`, `/sys`); other volumes appear as `/mnt/<id>`.
  No journal any more: a save builds the new file in a fresh inode and one directory-entry write switches the name over, so a power
  cut leaves the old file or the whole new one, and at worst garbage that `part check <id> fix` collects. Tested on a RAM disk
  (`tools/test/run_host_mwfs.sh`, 6216 checks) including a crash sweep of every operation at every possible sector write, a
  random run checked against a model, and an image built by the Python twin (`tools/mwfs.py`). **The disk layout changed**
  (kernel, then the icon catalog at LBA 1029, then the root volume at LBA 1733); disks written by alpha-8 and before are not
  converted, their documents are not carried over. `kernel/fs.h` keeps the slot API as an index of `/docs` (64) and `/progs` (32).
* **MiniShell** (the Terminal, renamed). The **prompt shows the current directory** (`/docs~# `). New commands with the familiar
  names: `ls cd pwd mkdir touch cat cp mv rm` (Windows `dir md type copy move del` and short MiniWin aliases `go look where dig new
  dup` work too), `del <path>`, `rd <file>`, `clear` (`cls`, `wipe`), `reboot` (`re`), `shutdown` (`poweroff`, `off`), `lsusb` (`plug`).
  **`part`** with `list info format mount unmount check create delete set merge` (destructive ones ask `YES`; partition tables are
  only written on MBR disks, primary entries 1-4, never over the running system). **`os-inst <id> <arch>`** takes `i386`
  (`x86_64` is refused: there is no 64-bit kernel); the installer now copies the system sectors and **formats** a fresh root
  filesystem over the rest of the target (up to 8 GB). The command parser takes up to five words.
* **USB** (`kernel/usb/`): **xHCI, EHCI and OHCI** host controller drivers and a HID driver: boot keyboards (with key repeat),
  mice and "USB tablets" (absolute pointers, as VirtualBox/VMware present by default) through a small report-descriptor parser,
  the mouse wheel, hot-plug. Verified on QEMU with the PS/2 controller removed (`-machine pc,i8042=off`). Not implemented: hubs,
  UHCI, USB storage. The EHCI-to-companion hand-off is written to the specification but QEMU cannot exercise it. Nothing was run on
  VMware, VirtualBox or real hardware.
* **Mouse wheel and scroll bars.** One scroll bar widget (`ui/scrollbar.h`): arrows, a thumb you can **drag**, page jumps, and the wheel
  (PS/2 IntelliMouse and USB). **Notepad** and **MiniShell** now have scroll bars (Notepad scrolls its text and follows the typing);
  MiniWeb and MiniFiles use the same widget.
* **Menu bars** in MiniShell (*Shell, View, Tools, Help*), MiniWeb (*Page, Sites, Help*) and MiniFiles (*File, View, Help*), each
  fitted to the app, built on a shared `ui/menubar.h`.
* **Renamed:** WEB.MWP -> **MINIWEB.MWP**, Terminal -> **MINISHELL.MWP** (desktop, title bars, status line, start menu, docs).
* **Fixed:** an IDE disk of 32 MB or more was reported as 128 GB (the IDENTIFY words 100-103 were misread); a machine without an
  i8042 controller (its ports read all ones) made the mouse driver loop forever.
* **Tests:** host suites 134 + 300 fuzz + 952 + 204 + 22 + 166 + 6216 + 15 checks, all passing; `qemu_osinst.sh` and the UI goldens
  were updated for the new layout. The old journal / torn-write tests were retired with the journals (their job is `host_mwfs_test.c`).
* **Documentation reviewed** end to end for this release: disk layout, files and disks, MiniShell, installing, MiniFiles, desktop and
  apps, drivers (USB), memory map, UI framework, testing, roadmap, README.

Not done from the alpha-9 list: **ring 3** (user mode and memory protection) -- it moves to alpha-10. Also planned for alpha-10:
an explorer-style MiniFiles and Save As, kerning, a full modularisation of the UI pieces and of the `kernel/` headers, memory
management and kernel modernisation, the SDK and a richer MWP API, icons in more places (see [ROADMAP.md](ROADMAP.md)).

## MiniWin 1.1-alpha-8 (2026-10)

* **Desktop grid.** All desktop icons are now one vertical list at a constant spacing: the five apps (NOTEPAD, SETTING, WEB,
  TERMINAL, MINIFILES), then a shortcut for every saved document, then one for every installed program (new `PROGRAM` icon from
  the pack), top to bottom, continuing at the top of the column to the right when the next one would not fit above the taskbar
  (`kernel/ui/icons.h` `DESK_CELL_X/Y`, `ui/desktop_files.h`). A double-click opens a document in Notepad or runs a program.
  Labels are two lines (name, extension) because names are user-chosen now. The UI test scripts' icon coordinates and all
  goldens were updated for the new layout (an intended change).
* **Notepad: Save As.** File > Save As opens a dialog with a file-name field (suggesting the current name, or `NEWDOC.TXT`);
  Enter or Save writes the document under that name into a free slot (a copy: the original stays) -- or just saves it if the
  name is its own -- Esc/Cancel/X leave everything untouched. Names are 1-31 characters of `A-Z a-z 0-9 . _ -`; a name another
  document already has is refused (case-insensitive) and the dialog stays open. Document names live in the slot header
  (`fs_doc_names[]`, `fs_name_ok`, `fs_save_slot_as`, `fs_find_by_name` in `kernel/fs.h`), so they survive reboots and show on the
  desktop, in MiniFiles, in `ls` and in the status line. The limit of 4 document slots is unchanged until the new filesystem.
* **`fetch`, fastfetch style** (Terminal): OS and version, uptime, shell, display, theme and language, CPU (brand string, measured
  MHz, load), GPU (name by PCI id, VRAM in use / total), memory (reserved / total), boot disk, IP address, document and program
  counts. `kernel/sysinfo.h` reads CPUID, the TSC against the PIT, the PCI list, the VESA controller block and the BIOS memory
  figure. "CPU load" is the share of each main-loop pass spent working rather than in the pacing spin (the kernel never halts the
  CPU, so the core itself is always busy); memory is what the kernel has reserved, not touched.
* **ATAPI CD/DVD driver** (`kernel/atapi.h`): `cd1`..`cd4`, read-only, polled PIO, 2048-byte sectors served as four 512-byte ones
  with a block cache. Verified on QEMU's `-cdrom` against a known file (byte sums of two sectors match). `os-inst` refuses a disc.
* **Version in one place** (`kernel/version.h`): the desktop hint said "1.1-ALPHA-1" for six releases; it, `ver` and `fetch` now
  follow `MW_VERSION`, and `tools/test/check_version.sh` compares it with the README and this file.
* **Logo license**: CC BY-SA 4.0 (`docs/logo/LICENSE`, LICENSING.md).
* **Documentation reorganised** into `docs/en/user/` (for people who run MiniWin), `docs/en/dev/` (for people who change it) and
  `docs/en/project/` (changelog, roadmap, licensing), with an index in `docs/en/README.md`. New user pages: getting started, desktop and
  apps, Terminal commands (with `fetch` explained), files and disks, troubleshooting (every start-up error in plain words), FAQ.
  New developer pages: contributing, drivers overview, adding a driver, memory map, `.MWP` programs, UI framework, and a
  **generated source map** (`tools/gen_source_map.py`: one line per file from its own header comment). `tools/test/check_docs.py`
  fails on a broken link or a mention of a `docs/` path that does not exist.

Not done yet from the alpha-8 list: OHCI/EHCI/xHCI (USB keyboard and mouse first), memory-management modernisation, the SDK and a
real MWP API, removing the 4 document / 4 program limits (needs the new filesystem). Not run on VMware/VirtualBox/real hardware.

## MiniWin 1.1-alpha-7 (2026-10)

* **Floppy boot (the VMware `MW-B01 BIOS_LBA_UNSUPPORTED (BIOS AH=01 DL=00)` error).** `DL=00` is BIOS drive 0: VMware had booted the
  image as a floppy, which has no extended (LBA) reads. Fixed end to end: stage 1 reads stage 2 by CHS when `DL < 80h` (and as a
  fallback after a failed extended read), stage 2 reads the kernel by CHS (geometry from INT 13h AH=08h, one track piece at a time
  through a bounce buffer, handed to the kernel at 0x50C), and the kernel has a floppy-controller driver (`kernel/fdc.h`, with
  `kernel/delay.h`, a PIT-based wait) so the system keeps running from the floppy as `fd1` (reads cached per 18-sector
  track, writes through). `build/os-image-floppy.img` (the image padded to 1.44 MB) is written by `tools/install_all.sh`.
  `MW-B01` is retired. QEMU: boot from a floppy, desktop with icons identical to the golden, a Notepad save lands on the floppy;
  not run on VMware itself.
* Tests: `qemu_storage.py` gained the three floppy scenarios.


## MiniWin 1.1-alpha-6 (2026-10)

* **Boot fixes for VMware / VirtualBox ("MiniWin: DISK READ ERROR").** Two behaviours of the loader that only QEMU's BIOS
  tolerates were removed: stage 2 kept its chunk counter in `CX` across INT 13h calls, and it reused one disk address packet
  (some BIOSes write the transfer count back into it). Now nothing needed after an INT 13h lives in a register, the packet is
  rebuilt for every call, `DS`/`ES` are reloaded, a failed read is retried after a disk reset and then with half as many sectors
  per call down to one, and stage 1 retries too. I could not reproduce the original report (Bochs, whose BIOS is VirtualBox's
  ancestor, boots the old loader fine; VMware has no emulator here), so this is a hardening against the known BIOS differences, not
  a confirmed root cause -- the new messages will say exactly what failed if it still does. [BOOT-PROCESS.md](../dev/BOOT-PROCESS.md)
* **Every boot error has a code and a name**, with the BIOS error code, sector and drive where they apply: `MW-B01
  BIOS_LBA_UNSUPPORTED` (e.g. the image attached as a floppy), `MW-B02 STAGE2_READ_FAILED`, `MW-B03 KERNEL_READ_FAILED`,
  `MW-B04`/`MW-B05` VBE, `MW-C01`-`C03` partition chain loader, `MW-K01 NOT_ENOUGH_RAM`, `MW-K02 VBE_PIXEL_FORMAT_UNSUPPORTED`.
  Verified by booting the image as a floppy and from a truncated disk.
* **CPU exceptions are caught** (`kernel/fatal.h`, IDT stubs in `kentry.asm`): the kernel had no interrupt descriptor table at
  all, so any fault was a triple fault and a virtual machine just reset. Now a blue screen shows `MW-K10 CPU_EXCEPTION_<NAME>`,
  the vector, error code, EIP and registers (also on serial).
* **NVMe driver** (`kernel/nvme.h`): NVMe SSDs (class 01:08:02; what VMware 17 and recent laptops use) as `nvme1`, ...:
  admin + one I/O queue pair, polled, 512-byte blocks through a bounce page, flush after writes, namespace 1. Boot disk location,
  `os-inst`, MiniFiles and the Terminal handle `nvme` ids. Tested on QEMU's `nvme` device (boot, two controllers, `os-inst`
  round trip, install-id boot, mixed with IDE).
* **Icon pack update, 61 icons** (was 55): new `A11Y`, `ERROR`, `HELP`, `NEXT`, `POWER`, `SEARCH`, `SECURITY`, `WARNING`; `ARMASM_Code`
  and `X86ASM_Code` are now one `ASM_Code` (with a 32x32); new sizes for `EARTH`, `PC`, `TERMINAL`. The catalog grew from 56 to
  **64 slots**, so the journals moved again (documents 1877 -> 1965, programs 1886 -> 1974; disks installed earlier keep
  working, see `kernel/fs.h`) and `os-inst` copies LBA 1261-1964.
* **Mouse cursors from the icon pack** (`third_party/icon-bundle/Images/Cursor/`, 5 PNGs): the arrow and the four resize pointers
  are now the pack's black-outline/white-fill shapes instead of the old single-colour ones (which disappeared on a black or white
  window). `tools/gen_cursors.py` generates `kernel/cursor_data.h` from the PNGs (`--check` is part of `run_host_font.sh`);
  `ui/cursor.h` draws them; the outline and fill colours are theme settings (`TH_CURSOR_OUTLINE`, `TH_CURSOR_FILL`). The resize
  cursors are a little bigger (11x7 and 7x11). All 15 + 15 + 6 UI goldens were re-recorded; the only pixels that changed are
  the cursor's.
* **The icon pack is licensed CC BY-SA 4.0** (author: SegFault777), not GPL: `third_party/icon-bundle/LICENSE` and `NOTICE.md`,
  [LICENSING.md](LICENSING.md), README.
* README: MiniWin logo at the top (6x nearest-neighbour enlargement of the supplied 128x32 PNG, no smoothing, `docs/logo/`),
  and the README text re-checked against the current version (storage drivers, shutdown, icons, boot errors, file and test
  lists, a pointer to the new [VIRTUAL-MACHINES.md](../user/VIRTUAL-MACHINES.md)).

Known: nothing here has been run on VMware, VirtualBox or real hardware. Not handled: VMware's e1000e/vmxnet3, VirtualBox's PCnet,
virtio, BusLogic, Paravirtual SCSI, NVMe namespaces other than 1 and 4K-block NVMe namespaces.

## MiniWin 1.1-alpha-5 (2026-10)

* **Shutdown really powers off** (`kernel/acpi.h`): Shut Down / the Terminal's `off` paint the usual "safe to turn off"
  message, then ask the machine to power off through ACPI S5 -- RSDP -> RSDT -> FADT (PM1a/PM1b control registers, SMI_CMD
  hand-off if the chipset is not in ACPI mode) and the `_S5_` sleep type read out of the DSDT bytecode without an AML
  interpreter. That covers QEMU, VMware, VirtualBox and ordinary PCs. Only under a hypervisor (CPUID bit) it also writes the
  QEMU/Bochs (0x604, 0xB004) and VirtualBox (0x4004) power-off ports. Every table is length- and checksum-checked; a firmware
  without usable tables just leaves the message on screen and halts, as before. Restart is unchanged (keyboard controller).
* **e1000 NIC models**: besides 82540EM (0x100E, QEMU / VirtualBox "MT Desktop") the driver now takes 82545EM (0x100F: VMware's
  "e1000", VirtualBox "MT Server"), 82543GC (0x1004: VirtualBox "T Server") and 82544GC (0x100C). DHCP verified on QEMU's
  82540EM, 82545EM and 82544GC models; 82543GC has no QEMU model and is untested.
* Tests: `tools/test/qemu_power.py` (Terminal `off` powers QEMU off on i440FX and Q35; with ACPI hidden it falls back and halts
  cleanly).

Known: VMware's e1000e (82574L) and vmxnet3, VirtualBox's PCnet-FAST III and virtio-net are not handled; the VirtualBox
power-off port and the S5 path on real hardware are untested.

## MiniWin 1.1-alpha-4 (2026-10)

* **SCSI driver for LSI Logic / Fusion-MPT controllers** (`kernel/mpt.h`): the one message protocol behind VMware's "LSI
  Logic" (parallel, PCI 1000:0030) and "LSI Logic SAS" (1000:0054) adapters, VirtualBox's "LsiLogic" and "LsiLogic SAS",
  QEMU's `-device mptsas1068` and the real 1030/1064/1068 chips. Resets the IOC, runs IOC Facts / IOC Init / Port Enable
  through the doorbell handshake, then polled SCSI I/O through request frames and the reply FIFO (one 512-byte sector per
  command through a bounce buffer, SYNCHRONIZE CACHE after writes). Disks are found by probing target ids 0-15 (INQUIRY +
  READ CAPACITY(10)); direct-access devices with 512-byte blocks only. `scsi1`, `scsi2`, ... are real storage ids now
  (`os-inst list`, `os-inst scsiN00`, MiniFiles' DISKS tab), and the kernel finds a boot disk that sits behind a SCSI
  controller like it does for IDE and SATA.
* Tests: `tools/test/qemu_storage.py` gained six SCSI scenarios (boot from SCSI, two targets, `os-inst scsi200` written and
  verified through MPT, the installed disk booted by install id, IDE boot with a SCSI disk present); the desktop golden is
  pixel-identical when booted from SCSI; the three-bus topology (IDE image + AHCI + SCSI) boots.

Known: run against QEMU's mptsas1068 only. VMware and VirtualBox implement the same MPI 1.x interface and the code follows
the standard driver sequence, but neither has been run here. Not handled: BusLogic, VMware Paravirtual SCSI, virtio-scsi,
NCR/Symbios 53C8xx, MPI2 chips (SAS2/SAS3: 1000:0072 and later), LUNs other than 0, disks with non-512-byte blocks.

## MiniWin 1.1-alpha-3 (2026-10)

* **Icon pack update** (`third_party/icon-bundle/`, installed by `tools/install_icons.py`): 55 distinct icons (was 47).
  Renamed: `C#_Code` -> `CS_Code`, `C++_Code` -> `CPP_Code`, `Doc` -> `doc` (names are matched case-insensitively and
  uppercased, so the catalog name `DOC` that the kernel looks up is unchanged). Added: `CSS_Code`, `Open`, `Open2`,
  `Program`, `Refresh`, `USB_2_0`, `USB_3_0_3_1_3_2_Gen_1`, `USB_3_2_Gen_2`, and 16x16 versions of `NAS`, `FD_12`, `FD_144`,
  `FD_50`, `Download_and_install` and `Upload`. Every previously existing icon is byte-identical, so no screen changes
  (classic, dark and MiniFiles goldens still match). The 56-slot catalog now has one spare slot.

## MiniWin 1.1-alpha-2 (2026-10)

* **AHCI driver** (`kernel/ahci.h`): SATA disks behind an AHCI controller (PCI class 01:06:01) -- the way a PC in
  native/AHCI mode, VirtualBox ("SATA"), VMware ("SATA") and QEMU's q35 / `ich9-ahci` present a disk. Polled, one command
  at a time, 48-bit DMA through a bounce sector, a cache flush after every write, BIOS/OS ownership hand-off. The
  `sata` storage ids are real: `sata1` is the first disk found. Before this a MiniWin booted from such a disk loaded
  (the BIOS reads it) and then found no storage at all.
* **Block layer** (`kernel/blk.h`): one numbered device table (ide1-4, then sata1-8) and `blk_read`/`blk_write`;
  `ata_read_sector()`/`ata_write_sector()` keep their signatures and now dispatch to the boot device whatever bus it is on.
  `ata_boot_pos`/`ata_boot_base` became `blk_boot_dev`/`blk_boot_base`.
* **Finding the boot disk** now works on every bus: an installed system by its install id, a stock image by comparing
  sector 0 with the copy the BIOS left at 0x7C00 (first match in table order). `pci_scan()` runs before it.
  [BOOT-PROCESS.md](../dev/BOOT-PROCESS.md)
* `os-inst`, `os-inst list` and MiniFiles' DISKS tab list and install onto `sataN` disks.
* **Kernel size relief:** the Korean font (245,784 bytes, half the image) is stored LZ4-compressed (62,755 bytes,
  `kernel/lz.h`, `tools/gen_hangul_font.py`) and inflated to `0x7D0000` at boot, verified by a checksum. Glyphs are
  byte-identical; image 517,614 -> about 337 KB, `.bss` headroom 6.7 KB -> 186 KB.
* Tests: `run_host_font.sh` (decoder + compressed table, ASan/UBSan), `qemu_storage.py` (eight boot topologies on IDE and
  AHCI plus an `os-inst sata200` round trip), `run_host_storage.sh` 157 checks.

Known: only QEMU's AHCI has been run; VirtualBox/VMware/real hardware use the same AHCI interface but are untested here.
SATA ports behind a port multiplier, ATAPI, 4K-native disks and AHCI controllers in a RAID-mode (class 01:04) are not handled.

## MiniWin 1.1-alpha-1 (2026-10)

* **MiniFiles** (`MINIFILES.MWP`): a file manager window with a FILES tab (documents and programs with size and a real
  CRC health check, open / run, two-click delete) and a DISKS tab (IDE disks and partitions with their storage ids).
  Desktop icon, start-menu entry, task-bar button. [MINIFILES.md](../user/MINIFILES.md)
* **`os-inst`**: `os-inst ?` (usage), `os-inst list`, `os-inst <id>` installs MiniWin on another disk or partition.
  Ids are `<type><disk><2-digit partition>` (`sata103`, `ide200` = whole disk). Confirmation required, never the running
  system, sector 0 written last, everything read back; an installation can live in a partition and on any IDE position.
  [OS-INSTALL.md](../user/INSTALLING.md), [STORAGE-IDS.md](../dev/STORAGE-IDS.md), [BOOT-PROCESS.md](../dev/BOOT-PROCESS.md)
* **Storage layer** (`kernel/storage.h`, a generalised `kernel/ata.h`): four IDE positions, IDENTIFY, MBR/EBR/GPT
  partitions. The boot loader passes the installation's base LBA and install id; the kernel finds its disk by them.
* Terminal: Up/Down scroll the history.
* The project is now licensed **GPL-3.0-only** (it was MIT up to 1.0); `SPDX-License-Identifier` in every source file.
  [LICENSING.md](LICENSING.md)
* Documentation: the guides listed in [README.md](../README.md).
* New test suites: `run_host_storage.sh` (153 checks, including the installer), `ui_golden_files.sh`, `qemu_osinst.sh`.
  The UI goldens were re-recorded (new desktop icon, start-menu entry, version text).

* New icon bundle (47 icons, adds the storage/drive icons): the catalog grew from 45 to 56 slots, so the write-ahead journals
  moved to LBA 1877/1886 (free headroom is now LBA 1935-2047); `build.sh` now also checks the journals against the
  catalog. MiniFiles rows show 16x16 icons. [DISK-LAYOUT.md](../dev/DISK-LAYOUT.md)

Known: kernel image 517,614 of 524,288 bytes; see [ROADMAP.md](ROADMAP.md).

## MiniWin 1.0 (2026-10)

1.0 is the hardening release: no new features after 1.0-pre-29, every finding of two bug audits fixed and each
one covered by a regression test that fails without the fix. The release candidates, in order:

| build | what was fixed |
|---|---|
| 1.0-rc-1 | **critical**: ATA status polling could hang the whole kernel; a partly read program could be executed; TCP accepted any SYN-ACK from the right 4-tuple |
| 1.0-rc-2 | **critical**: IP/UDP checksums were never verified; TCP booked segments that never left the host as sent (new `IP_SEND_*` results); NIC drivers reported success when transmission never completed (and the e1000 TX-done bit was never actually re-read) |
| 1.0-rc-3 | protocol validation: TCP RST, TLS record headers and ServerHello, ARP cache poisoning, DNS answer binding, DHCP reply binding and a real lease lifecycle (renew / rebind / expire) |
| 1.0-rc-4 | storage: crash-safe journaled saves with CRC-32, oversized files refused instead of truncated, damaged files refused instead of opened, honest "save failed" UI |
| 1.0-rc-5 | oversized HTTP responses fail instead of showing a cut-off page, "page too big" notice, HTTP token lists, critical X.509 extensions and keyUsage, URL-encoding overflow, TCP peer window |

Known limits that are documented rather than fixed: no TLS 1.3, no certificate revocation or name-constraint
enforcement (such certificates are refused when critical), resolved ARP entries never expire, the disk journal
assumes a drive writes a single sector atomically and in order, and real-world TLS chains from public sites could
only be checked against the embedded roots in the development sandbox.
