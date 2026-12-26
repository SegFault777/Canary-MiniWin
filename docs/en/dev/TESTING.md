# Testing

Everything below runs locally, and GitHub Actions runs it for every push (see "Continuous integration" right below). The **host** suites compile the real kernel
modules (a test `#include`s the `.c`) with `gcc` and need no emulator; the **QEMU** suites boot the real image. Run from the
repository root. `tools/test/run_host_all.sh` runs every host suite and prints one line each.


## Continuous integration (GitHub Actions)

`.github/workflows/ci.yml` builds MiniWin and runs every test that does not need a person, on every push to `main`, on every pull request and on demand (Actions > CI > Run workflow).
`tools/ci/setup.sh` installs the tools on a clean Ubuntu 24.04, so any job can be repeated by hand: install, then the command in the table.

| job | what it runs | notes |
|---|---|---|
| Build and static checks | `./build.sh`, `tools/install_all.sh`, then `check_headers.sh`, `check_docs.py`, `check_version.sh`, `check_rust_abi.py` | the checks come after the build because some headers include a file the build generates; the images are kept as the artifact `images` for 14 days; the job summary shows the packed kernel size and the headroom |
| Host test suites | `tools/test/run_host_all.sh` | every `run_host_*.sh`; the logs of a failed suite are kept |
| Golden screens (classic, dark, files, setting, startmenu) | `ui_golden.sh check [dark]`, `ui_golden_files.sh check`, `ui_golden_setting.sh check`, `ui_golden_startmenu.sh check` | each boots the OS in QEMU (without KVM, like the reference screens) and compares the screenshots pixel for pixel; the screenshots of a failed run are kept; a failing run is repeated once, because the tours wait fixed times; a golden directory may hold an `ignore.txt` (`<scene> x0 y0 x1 y1`) for a rectangle that is live by nature (the screen-saver clock on the Display page) |
| End to end (usb-xhci, usb-ehci, usb-ohci, live-iso, web) | `qemu_usb_storage.sh <controller>`, `qemu_iso.sh` (with `SKIP_BUILD=1`, on the images the job has just built), `tools/ci/http_smoke.sh` (MiniWeb against `webserver.py`: `/chunked`, and the hostile `/evil1` and `/evil2` of issue #1) | |
| Screenshots of the multi-window tests | `qemu_terminals.sh`, `qemu_files.sh`, `qemu_web.sh`, `qemu_kill.sh` | these only take screenshots and do not judge them, so the job cannot fail the run and runs only when the workflow is started by hand; the PNGs are the artifact `multi-window-screens`, for a person to look at |
| uefi (x86_64, aarch64) | `tools/build_<arch>.sh`, `qemu_uefi.sh` / `qemu_aarch64.sh` | the disk boots under OVMF / AAVMF and the serial log has the tick check (and on AArch64 the DHCP lease); the log and a screenshot are kept |
| new-toolchain | `./build.sh`, `tools/install_all.sh` with gcc 14 and the newest stable rustc | what a current machine builds with: this is where a change in either shows first (and the 32-bit kernel's byte budget, which newer compilers use more of) |
| cmake | `cmake -S . -B build-cmake`, `cmake --build build-cmake`, `--target check` | the CMake front end |
| windows | `build.bat`, then CMake, on a Windows runner with WSL (Ubuntu 24.04) | that the Windows way in works, from a checkout made by git for Windows |
| All checks | | one result for the whole run (the other jobs it waits for must all have passed) -- the one to require in a branch protection rule |

When a golden screen changes on purpose, record it as before (`ui_golden.sh record`, ...) and commit the new PNGs with the change; a failed golden job leaves the screenshots to compare with.

## Host suites (seconds)

| suite | command | what it covers |
|---|---|---|
| rust | `tools/test/run_host_rust.sh` | the Rust half's unit tests (`cargo test --lib`: scheduler policy, bitmap, page frames and their owners) and `check_rust_abi.py`, which compares `include/kernel/rust.h` with the Rust sources and the C definitions (it also runs in `build.sh`, and its `--self-test` shows that it notices 15 kinds of mismatch) |
| rust target | `tools/test/run_host_rust_target.sh` | `tools/rust_target.py` adapts all three target specs when run as an ordinary user (as `nobody` if the test itself runs as root: a probe that writes where only root can is invisible to root), from a directory with a space and parentheses in its name |
| prompt | `tools/test/run_host_prompt.sh` | the text of MiniShell's `user@pc:directory$` prompt and the positions of its coloured pieces (empty and too-small buffers, a directory that is too long and keeps its end, a cut that never lands inside a Hangul syllable, root and user), and the PC-name rules, 165 checks; nine deliberate bugs are all caught (`-m32` not needed, ASan/UBSan) |
| usb ehci | `tools/test/run_host_ehci.sh` | the EHCI driver against a fake EHCI controller (asynchronous ring, qTD/QH overlay, five buffer pages, short packets and the alternate pointer, three transaction-error tries) and a fake device that enforces the data toggle: control and bulk transfers, page-crossing buffers, NAK / STALL / error / babble / timeout, 107 checks; twelve deliberate bugs in the driver are all caught (`-m32`, ASan/UBSan) |
| usb uhci | `tools/test/run_host_uhci.sh` | the UHCI driver against a fake UHCI controller (I/O-port registers, the frame list, queue heads, TDs as single transactions, the worst-case short-packet stop, a low-speed bit that must match the device, the queue head moving on a frame late) and the toggle-enforcing fake device: ports, control transfers (8- and 64-byte packets, short and long data stages, OUT data, errors, timeouts), interrupt endpoints, slots, 100 checks; seventeen deliberate bugs are all caught (`-m32`, ASan/UBSan) |
| usb hid | `tools/test/run_host_hid.sh` | the HID keyboard code against the kernel's real millisecond clock: a press is typed once, repeat starts after 500 ms and runs every 40 ms, a release stops it (this would have caught the doubled keys of 1.1-alpha-15) |
| usb ohci | `tools/test/run_host_ohci.sh` | the OHCI driver against a fake OHCI controller (control and bulk lists, skipped and halted EDs, explicit toggles, buffer rounding, the two-page buffer rule, three error tries, the done queue) and the same toggle-enforcing fake device (`host_usb_fakedev.h`, shared with the EHCI test): control and bulk transfers, page-crossing buffers, NAK / STALL / error / babble / timeout, packet sizes 32 and 64, 99 checks; fifteen deliberate bugs are all caught (`-m32`, ASan/UBSan) |
| usb storage | `tools/test/run_host_msc.sh` | `msc.c` against a fake Bulk-Only device: the CBW/CSW bytes, tags, the 8-sector read window, writes, stall / wrong tag / phase error / short status recovery, write protection, not-ready drives, 2048-byte blocks, optical drives, the four-drive table, unplugging (49 checks) |
| headers | `tools/test/check_headers.sh` | every header under `src/` compiles on its own (also under `-DMW_AUTOTEST_URL`) |
| web | `tools/test/run_host_web.sh` | HTTP response parsing (Content-Length, chunked, token lists, oversize), POST, HTML engine basics |
| engine | `tools/test/run_host_engine.sh [N]` | HTML/CSS/layout engine, form encoding, incomplete-page detection, fuzz loop (`N` iterations) |
| crypto | `tools/test/run_host_crypto.sh` | AES/GCM/SHA/HMAC/RSA/ECC/X25519 against OpenSSL & hashlib vectors, the embedded trust store |
| critical | `tools/test/run_host_critical.sh` | ATA timeouts, a partly-readable program never counting as loaded (read errors, CRC mismatch), TCP/IP/UDP checksums, TCP send failures, RST/window, ARP, DNS, DHCP (incl. lease renew/rebind/expire), TLS record headers and ServerHello. Runs the real headers against a fake ATA controller, NIC and RTC |
| x509 | `tools/test/run_host_x509.sh` | certificate extensions: 19 OpenSSL-generated variants (critical/non-critical, keyUsage, CA flags) |
| storage | `tools/test/run_host_storage.sh` | storage ids, IDENTIFY, MBR/EBR/GPT parsing, `st_resolve` refusals, and **the installer**: whole disk, partition, existing boot code, logical, GPT, write failures (during the copy, during the filesystem format, at the boot sector), silently lost writes, read failures, self-install; the new root volume must open and check clean. Fake four-position IDE controller; ASan + UBSan |
| mwfs | `tools/test/run_host_mwfs.sh` | the file system (`mwfs.h`, `vfs.h`) on a RAM disk: files from 0 bytes past the double-indirect boundary, nested directories, a full volume, path normalisation, mounts and cross-volume copy/move, a 4000-step randomized run checked against a model, a **crash sweep** (every operation cut off after every possible number of sector writes: old-or-new, nothing referenced-but-unmarked, clean after `check fix`) and an image built by `tools/mwfs.py`. ASan + UBSan |
| mwp | `tools/test/run_host_mwp.sh` | the `.mwp` trailer parser (`mwp_trailer.h`) on files made by `tools/mwp_pack.py` and on 20,000 damaged copies, each in an exact-size heap block so one byte of overread is an ASan error; and the SDK's `mw_libc.h` (strings, `mw_snprintf`, `mw_isqrt`, `mw_muldiv` against 64-bit arithmetic, sine, sort). ASan + UBSan |
| mm | `tools/test/run_host_mm.sh` | the memory manager (`mm.h`) on an 8 MB array, linked with the Rust crate (`cargo build --lib` for the host): page runs and exhaustion, refused bad frees, owners (nobody frees another's pages), the largest free run, damage to the frame tables found by `mm_check`, heap alignment, split/merge, chunk growth and release, `krealloc`, double free, a smashed header found by `mm_check`, and a 60,000-step random run where every live block carries a pattern checked when it is freed. ASan + UBSan |
| shells | `tools/test/qemu_terminals.sh [image]` | opens MiniShell four times from the desktop icon (the fifth is refused with a sentence), `go /progs` in the first and `where` in the second (the directories and the logins are separate), closes the front one and opens it again (it starts empty), runs `mem` in the first (the heap is consistent, nothing refused); six screenshots to look at |
| MiniFiles, several windows | `tools/test/qemu_files.sh` | opens MiniFiles four times from the Start menu (each in `/`, each with a folder of its own), the fifth is refused with a sentence, File > Close of the front window and opening again three times, then `mem` (heap consistent, nothing refused); screenshots in `/tmp/files_*.ppm` |
| MiniWeb, several windows | `tools/test/qemu_web.sh` | with `tools/test/webserver.py` on port 80 of the host: opens MiniWeb four times, `/chunked` in the first and `/evil1` in the second, the fifth is refused, task bar and title bar switching shows each window's own page, closing the owner hands the engine to the first, `mem`; screenshots in `/tmp/web_*.ppm` |
| kill | `tools/test/qemu_kill.sh [image]` | runs SPIN.MWP, lists it with `ps` (whose last line should count preemptions "in the kernel"), ends it with `kill 0`, lists again (two screenshots to look at) |
| file lock | `tools/test/qemu_fslock.sh [image]` | a ring-3 program writes and reads back a 16 KB file for ever while MiniShell copies, lists and removes files on the same volume; fails on any mismatch. `ps` in the screenshot counts the file calls preempted and the waits |
| mwpm index | `tools/test/run_host_mwpm.sh` | the reader of the package index (`src/apps/mwpm_index.c`) on good, broken, truncated and random input, with ASan + UBSan |
| mwpm | `tools/test/qemu_mwpm.sh [image]` | `mwpm update`, `search`, `info`, `install hello` against the real repository on GitHub; CI runs it in a job of its own, outside "All checks" |
| mwpm install | `tools/test/qemu_mwpm_install.sh` | offline: a test kernel fetches from a local server; install with a dependency, kept across a reboot, upgrade, remove (refused while needed), a changed file refused, nothing kept on the Live CD (leaves the test image in `build/`) |
| instances | `tools/test/qemu_instances.sh [image]` | builds a single-instance variant of `spin.c` (`@mwp instances: single`), installs it as ONCE.MWP into a copy of the image and starts ONCE twice and the stock SPIN twice from MiniShell: the second ONCE must be refused with a sentence, both SPINs must run, `ps` lists three programs (two screenshots to look at) |
| memfill | `tools/test/run_host_memfill.sh` | `mm_zero()` and `mm_copy()` (`mm.h`), the `rep stosl` / `rep movsl` code the kernel runs, built with `gcc -m32`: every length from 0 to 40 bytes at eight alignments with guard bytes on both sides, so the 1 to 3 bytes behind the last whole word are handled exactly and not one byte more is touched (658 checks; four deliberate bugs are caught) |
| ttf | `tools/test/run_host_ttf.sh` | the TrueType rasterizer (`ttf.h`): the five Galmuri TTFs (downloaded to `/tmp/galmuri` on first run, skipped without network) must reproduce the font pack's bitmap faces pixel for pixel (56,590 glyphs), other system fonts must render, a CFF `.otf` must be refused, and 700 damaged or random fonts per file must not crash it. ASan + UBSan |
| cursor | `tools/test/run_host_cursor.sh` | the pointer trails of `ui/cursor.h` (Settings > Mouse > Motion): `draw_cursor()` with a fake millisecond clock and a canvas -- one pointer without trails, n-1 ghosts at the last samples (28 ms apart) with them, none at (0,0) or at stale positions when they are switched on, none once the pointer stands still, and a sample every 6th frame when the clock does not run. ASan + UBSan |

Counts at 1.1-alpha-12 (the others unchanged since alpha-10): kerning 76115 (`host_kern_test.c`, run by `run_host_font.sh`: for every pair of ASCII letters the advance fits the cell, a pair never moves more than 2 px or apart, and no two letters touch). Counts at 1.1-alpha-10: web 134, engine fuzz 300 iterations, crypto 952, critical 204 (the rest of the old 416 tested the retired slot journals; their job is `mwfs` now), x509 22, storage 166, mwfs 6224, mm 29647, font + cursor 15 (`run_host_font.sh`).
Other checks:

| script | what it checks | time |
|---|---|---|
| `tools/test/check_docs.py` | every relative link in the README and `docs/` resolves, every `docs/...` path mentioned in the sources exists, `SOURCE-MAP.md` is current | seconds |
| `tools/test/check_version.sh` | `include/kernel/version.h`, the README ("Current version") and the first CHANGELOG entry name the same version | seconds |
| `tools/test/qemu_storage.py` | boots IDE, AHCI, SCSI, NVMe, floppy and ATAPI topologies in QEMU: boot disk found, `os-inst` onto a second disk and booting the result, a Notepad save landing on the floppy, a known disc read back (the root filesystem it writes is compared too) | about 10 minutes |
| `tools/test/qemu_power.py` | MiniShell's `shutdown` powers QEMU off (i440FX, Q35; ACPI hidden -> fallback) | 1 minute |
| `tools/test/ui_golden.sh`, `ui_golden_files.sh` | pixel-exact screenshot tours (classic and dark themes, MiniFiles) | 3 minutes each |

A suite prints
`N checks, M failures` and exits non-zero on any failure.

## QEMU suites (minutes)

| suite | command | what it covers |
|---|---|---|
| UI goldens | `tools/test/ui_golden.sh check classic` / `check dark` | 15 screenshots of a scripted tour, compared pixel for pixel; `record` rewrites them (only for an *intended* visual change) |
| MiniFiles goldens | `tools/test/ui_golden_files.sh check` | 8 screenshots of the file manager (list, selection, delete armed, new folder, rename, View menu, the disks in `/mnt`); its clicks are coordinates, and kerning narrows the menu titles and text buttons, so re-aim them when a label changes |
| Settings goldens | `tools/test/ui_golden_setting.sh check` | 6 screenshots of SETTING.MWP (language, display with a 24-hour clock and a Teal desktop, mouse, text, kerning off, a shrunk window with all three scroll bars). The tour must not change the pointer speed: the harness moves the mouse in relative steps |
| plain HTTP | `NIC=rtl8139\|e1000 tools/test/qemu_plain_http.sh 30 small.html` | DHCP, ARP, TCP and the HTTP client against `tools/test/webserver.py` |
| TLS | `mkdir -p /tmp/pki; tools/test/tls_e2e.sh rsa rsa 45 -tls1_2 -cipher ECDHE-RSA-AES128-GCM-SHA256 -curves X25519` | the whole stack to an `openssl s_server` (success = `RESULT https-ok`); `LEAF_KU=` / `LEAF_EXTRA=` make negative certificates |
| os-inst | `tools/test/qemu_osinst.sh` | installs onto a second disk (whole disk, then a partition behind a blank MBR), boots the result alone on the primary and the secondary channel, and checks the disk bytes: the copied sectors, the freshly formatted root filesystem filling the target, nothing else touched (about 4 minutes) |
| USB storage | `tools/test/qemu_usb_storage.sh [xhci\|ehci\|ohci]` | a stick on QEMU's xHCI (or EHCI or OHCI): format, mount, copy, check; then a second boot reads the file off it (about two minutes each) |
| ring-3 call cost | `tools/test/qemu_r3bench.sh [image] [icount\|tcg]` | installs `sdk/examples/r3bench.c` into a copy of the image, runs it from MiniShell and prints what one `int 0x80` costs (empty call, one output buffer, one string, alloc + free). `icount` (default) runs QEMU with `-icount shift=0`, so the number is guest instructions and is the same every time: compare two builds with it. There is no KVM in the build sandbox, so no number here is a cycle count of a real CPU |
| USB input | by hand, see below | the three controller types and the input devices on them |

Tools you need: `nasm`, `qemu-system-x86`, `gcc` with 32-bit support (`gcc-multilib`), `python3` with Pillow (screenshots)
and `cryptography` (crypto vectors), `openssl`.

## Testing USB by hand

There is no scripted USB suite yet; this is how the driver was verified, and how to repeat it. QEMU's PS/2 controller can be removed so the
USB path is the only way in (the kernel must then treat the empty `0x60/0x64` ports as "no controller"):

    qemu-system-i386 -machine pc,i8042=off -drive file=build/os-image.img,format=raw \
        -device qemu-xhci,id=x -device usb-kbd,bus=x.0 -device usb-mouse,bus=x.0 -device usb-tablet,bus=x.0
    # or  -device usb-ehci,id=e ... bus=e.0     or  -device pci-ohci,id=o ... bus=o.0     or  -device piix3-usb-uhci,id=u ... bus=u.0
    # ALWAYS give  port=N  (usb-kbd,bus=u.0,port=1): with no port QEMU plugs a hub into the last free port as soon as one is left, and a device behind a hub is invisible
    # the serial log (-serial file:...) says "[USB] keyboard ready on xhci0 port 5 ...";  lsusb in MiniShell shows the same

Drive it with the monitor (`tools/test/qemu_mon.py`): `move`/`click` for a relative mouse and `key`/`type` for the keyboard. With a `usb-tablet` attached QEMU sends the monitor's relative mouse moves to the tablet (absolute: the cursor sticks in a corner); `raw info mice` lists the pointers and `raw mouse_set N` picks the `usb-mouse`. Check the keyboard by typing into NOTEPAD, where the text shows: a password prompt hides it, and a doubled key looks like "the two do not match". A tablet takes
absolute positions through QMP `input-send-event` (0..32767), its buttons through the HMP `mouse_button`; the wheel is `mouse_move 0 0 <dz>`.
Another QEMU already holding the image gives "Failed to get write lock": kill it first. Not testable on QEMU: the EHCI-to-companion hand-off,
because QEMU's EHCI models accept full-speed devices on their own ports.

## How the tests are kept honest

* Each fix was verified **against the code without it**: the same test is run on the pre-fix tree (it fails or hangs) and on
  the fixed one (it passes).
* **Mutation checks.** Take a finished fix, revert *one line* of it in a scratch copy of the tree, run the suite: it must
  fail. If it still passes, the test does not actually protect that line. (A small script that copies `kernel/` and
  `tools/` to `/tmp`, applies one textual replacement and runs a suite is enough.) The suites above caught every mutation
  tried: about 60 across the 1.0 hardening work and the installer.
* The fault injection in the fake controllers (refused writes, silently dropped writes, unreadable sectors, a power cut
  after N writes, a stuck-busy drive, a floating bus) is how failure paths are exercised: they can't be produced by a
  healthy emulated disk.

## Things the tests do not cover

Real hardware (everything is QEMU and fake controllers), real-world TLS chains from public sites (only the embedded roots
were checked for compatibility), a drive that reorders or half-writes a sector, and the BIOS of a real PC booting an
installed disk.

## The x86-64 kernel under UEFI (1.1-alpha-15-w)

`tools/build_x86_64.sh` builds the 64-bit kernel and a GPT disk (`build-x86_64/os-image-uefi.img`); `tools/test/qemu_uefi.sh [disk] [seconds] [qemu args]` boots it with `qemu-system-x86_64`, OVMF (`/usr/share/OVMF`)
and an xHCI controller with a keyboard and a tablet, waits, and leaves the serial log in `/tmp/mw_uefi_serial.log` (the loader's lines, then the kernel's `[BOOT]` and `[USB]` lines) and a screenshot in `/tmp/mw_uefi_screen.png`;
QEMU keeps running, with a QMP socket at `/tmp/mw_uefi_qmp.sock` that `tools/test/qmp_input.py` drives (`click X Y [double]` -- ABSOLUTE positions, which is what the tablet takes -- `type`, `key`, `shot`, `sleep`).
What it checks by hand today: the loader's lines, the desktop, a double click opening Notepad, text typed into it, a 32-bit program (HELLO.MWP, in compatibility mode) running with its clock and free RAM, and `lsusb`-style
lines of the xHCI keyboard and tablet in the log. There is no golden set for the 64-bit kernel yet.

## The AArch64 kernel (1.1-alpha-15-x)

`tools/build_aarch64.sh` (after `./build.sh`; needs `aarch64-linux-gnu-gcc`, clang, lld, mtools -- `tools/check_tools.sh aarch64` lists what is missing) makes `build-aarch64/os-image-uefi.img`;
`tools/test/qemu_aarch64.sh [disk] [seconds] [qemu args]` boots it on `qemu-system-aarch64` (`virt`, `highmem=off`, a Cortex-A72, AAVMF from `/usr/share/AAVMF`, `ramfb`, an NVMe disk, an e1000 network card, xHCI with a keyboard and a tablet) and leaves
the serial log in `/tmp/mw_a64_serial.log`, a screenshot in `/tmp/mw_a64_screen.png` and QMP at `/tmp/mw_a64_qmp.sock` (drive it with `tools/test/qmp_input.py`, as for the x86-64 disk). By hand today: the loader's lines, the
`[BOOT]` and `[USB]` lines, the desktop, a double click opening Notepad, text typed into it, and a double click on an external program (HELLO.MWP) answering with the refusal in the status line instead of crashing.

## Strictness checks (1.1-alpha-15-y)

* `tools/test/run_host_acpi.sh` -- the ACPI reader on tables built byte by byte: every field offset, every rejection (bad checksum, wrong signature, a length past the end, an entry above 4 GB, a thousand bogus entries,
  an MADT entry that overruns). Add a case here whenever the reader learns a table; a field read from the wrong offset (it happened once: the GICC base) would otherwise only show up on hardware.
* **Poison**: `MW_POISON=1 tools/build_x86_64.sh` (or `build_aarch64.sh`) makes a disk whose `BOOT.CFG` has `poison=1`: the UEFI loader fills every page the firmware calls free with 0xA5 first. A kernel that boots, runs
  Notepad and opens MiniFiles from that state does not assume zeroed RAM; anything that goes wrong only there is an uninitialised-memory bug.
* The boot log's own checks: `[TIMER] tick check` (about 50 interrupts in 50 ms), `[APIC] I/O APIC self-check` (about 20), and the `[TIME] time base:` line. `qemu-system-x86_64 -machine q35,hpet=off` leaves only the ACPI PM timer;
  `qemu-system-aarch64 ... -machine virt,highmem=off,gic-version=3` (`MW_GIC=3 tools/test/qemu_aarch64.sh`) runs the GICv3 path.

## Paging in QEMU (`tools/test/qemu_paging.sh`)

Boots the image, starts `CRASHTST.MWP` (`sdk/examples/crash.c`) in a window and provokes, one fresh boot each, a write to address 0, a read
from 0, a write into the kernel's code, a runaway recursion, a divide by zero and an invalid instruction. For each it requires the serial
log to say `PROGRAM STOPPED: <that fault>` and QEMU's `-d cpu_reset` log to show no reset (no triple fault). About 7 minutes.
