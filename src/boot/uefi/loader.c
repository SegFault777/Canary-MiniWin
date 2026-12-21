/* SPDX-License-Identifier: GPL-3.0-only */
/* loader.c -- MiniWin's UEFI boot loader (1.1-alpha-15-w): BOOTX64.EFI on x86-64, BOOTAA64.EFI on AArch64. One source, two builds (tools/build_uefi.sh).
 *
 * WHAT IT DOES, in the order it does it:
 *   1. finds the graphics output (GOP) and picks a video mode the kernel can draw in (640x480 first: the kernel's back buffer is sized for it);
 *   2. reads \MINIWIN\KERNEL.BIN -- the kernel, a flat binary linked at MW_KERNEL_BASE (0x900000 on x86-64) -- from the EFI system partition it was started from,
 *      into pages it asks the firmware for AT that address, and \MINIWIN\BOOT.CFG (which sector the MiniWin volume starts at, and its install id);
 *   3. asks the firmware for the memory map, works out how much contiguous RAM the kernel can have, and leaves the boot services (the firmware stops using the machine);
 *   4. hands over to the architecture's code (src/arch/<arch>/boot/handoff.c), which describes the machine to the kernel and jumps into it.
 * The kernel never sees UEFI again: it has its own drivers for the disk, the keyboard, the mouse and the network, which is why none of the firmware's
 * protocols are kept. (The one thing the firmware still has that the kernel does not is its runtime services -- the clock and the reset button -- left alone on purpose.)
 *
 * WHAT IT DOES NOT: it is not a boot MENU, and it does not read a configuration beyond BOOT.CFG; it does not set up secure boot (the image is unsigned);
 * it does not load a program or a font -- the kernel finds those on the MiniWin volume itself.
 * Every line it says goes to the screen AND to the arch's debug serial port (mw_dbg_putc), which is how the tests read it. */
#include "boot/uefi/efi.h"
#include "kernel/bootinfo.h"
#include "kernel/types.h"

void mw_dbg_putc(char c);                                             /* arch: the first serial port (COM1 on x86-64, the PL011 of QEMU's virt on AArch64) */
void mw_handoff(const mw_bootinfo_t *bi) __attribute__((noreturn));   /* arch: boot services are gone; describe the machine and jump */
extern const u64 mw_kernel_base;                                      /* arch: where the kernel must be loaded */
extern const u64 mw_kernel_max_bytes;                                 /* arch: how big its region is, .bss included */
extern const u64 mw_ram_min_bytes;                                    /* arch: the least contiguous RAM it needs from mw_ram_start up */
extern const u64 mw_ram_start;                                        /* arch: the address the contiguous run is measured from */

static EFI_SYSTEM_TABLE *ST;
static EFI_BOOT_SERVICES *BS;
static mw_bootinfo_t bi;
static int poison_ram;                                                /* BOOT.CFG "poison=1": fill the free RAM with 0xA5 before the kernel starts (see poison_free_ram) */
static UINT8 memmap_buf[96 * 1024];                                   /* the firmware's memory map (OVMF's is about 10 KB; real machines have a few hundred entries) */

/* ---- tiny helpers (no libc: clang may still emit calls to these) ---- */
void *memset(void *d, int c, unsigned long long n) { UINT8 *p = d; while (n--) *p++ = (UINT8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long long n) { UINT8 *p = d; const UINT8 *q = s; while (n--) *p++ = *q++; return d; }

static void say(const char *s) {                                      /* ASCII to the screen console and the debug serial port */
    CHAR16 w[2]; w[1] = 0;
    for (; *s; s++) {
        mw_dbg_putc(*s);
        if (ST && ST->ConOut) { if (*s == '\n') { w[0] = '\r'; ST->ConOut->OutputString(ST->ConOut, w); } w[0] = (CHAR16)(UINT8)*s; ST->ConOut->OutputString(ST->ConOut, w); }
    }
}
static void say_hex(UINT64 v) {
    static const char hx[] = "0123456789ABCDEF"; char b[19]; b[0] = '0'; b[1] = 'x';
    int n = 2, started = 0;
    for (int sh = 60; sh >= 0; sh -= 4) { int d = (int)((v >> sh) & 15); if (d || started || sh == 0) { b[n++] = hx[d]; started = 1; } }
    b[n] = 0; say(b);
}
static void die(const char *why) {                                    /* nothing to return to: say it and stop (a boot menu would be next in the firmware's list) */
    say("\n[MiniWin UEFI] ERROR: "); say(why); say("\n");
    for (;;) { if (BS) BS->Stall(1000000); }
}

/* ---- the graphics mode ---- */
static int mode_ok(const EFI_GOP_MODE_INFO *m) {                      /* 32 bits per pixel, red-green-blue or blue-green-red, and small enough for the kernel's back buffer */
    if (m->PixelFormat != PixelBlueGreenRedReserved8BitPerColor && m->PixelFormat != PixelRedGreenBlueReserved8BitPerColor) return 0;
    if (m->HorizontalResolution > 854 || m->VerticalResolution > 480) return 0;     /* 0x400000..0x52C000 holds 640x480x4; 854x480 gets its own room (memmap.h) */
    return m->HorizontalResolution >= 320 && m->VerticalResolution >= 200;
}
static void pick_mode(void) {
    EFI_GOP *gop = 0;
    if (EFI_IS_ERR(BS->LocateProtocol(&EFI_GOP_GUID, 0, (void **)&gop)) || !gop) die("the firmware has no graphics output (GOP)");
    UINT32 best = 0xFFFFFFFFu; UINT64 best_area = 0;
    for (UINT32 i = 0; i < gop->Mode->MaxMode; i++) {
        EFI_GOP_MODE_INFO *info; UINTN sz;
        if (EFI_IS_ERR(gop->QueryMode(gop, i, &sz, &info)) || !mode_ok(info)) continue;
        UINT64 area = (UINT64)info->HorizontalResolution * info->VerticalResolution;
        if (info->HorizontalResolution == 640 && info->VerticalResolution == 480) { best = i; break; }       /* the mode the kernel's user interface is made for */
        if (area > best_area) { best_area = area; best = i; }
    }
    if (best == 0xFFFFFFFFu) {
        say("[MiniWin UEFI] the firmware offers these graphics modes:\n");
        for (UINT32 i = 0; i < gop->Mode->MaxMode; i++) {
            EFI_GOP_MODE_INFO *info; UINTN sz;
            if (EFI_IS_ERR(gop->QueryMode(gop, i, &sz, &info))) continue;
            say("  "); say_hex(info->HorizontalResolution); say("x"); say_hex(info->VerticalResolution); say(" format "); say_hex(info->PixelFormat); say("\n");
        }
        die("no graphics mode of at most 854x480 in 32 bits: the kernel cannot draw in the modes this firmware offers");
    }
    if (EFI_IS_ERR(gop->SetMode(gop, best))) die("the graphics mode could not be set");
    const EFI_GOP_MODE_INFO *m = gop->Mode->Info;
    bi.fb_base = gop->Mode->FrameBufferBase; bi.fb_w = m->HorizontalResolution; bi.fb_h = m->VerticalResolution;
    bi.fb_pitch = m->PixelsPerScanLine * 4u; bi.fb_bpp = 32;
    bi.red_size = bi.green_size = bi.blue_size = 8; bi.green_shift = 8;
    if (m->PixelFormat == PixelBlueGreenRedReserved8BitPerColor) { bi.red_shift = 16; bi.blue_shift = 0; } else { bi.red_shift = 0; bi.blue_shift = 16; }
    say("[MiniWin UEFI] video mode "); say_hex(bi.fb_w); say("x"); say_hex(bi.fb_h); say(" frame buffer "); say_hex(bi.fb_base); say("\n");
}

/* ---- files on the system partition ---- */
static CHAR16 *ucs(const char *s, CHAR16 *out) { int i = 0; for (; s[i]; i++) out[i] = (CHAR16)(UINT8)s[i]; out[i] = 0; return out; }
static EFI_FILE *root;
static void open_root(EFI_HANDLE image) {
    EFI_LOADED_IMAGE *li = 0; EFI_SIMPLE_FILE_SYSTEM *fs = 0;
    if (EFI_IS_ERR(BS->HandleProtocol(image, &EFI_LOADED_IMAGE_GUID, (void **)&li)) || !li) die("cannot read the loaded-image protocol");
    if (EFI_IS_ERR(BS->HandleProtocol(li->DeviceHandle, &EFI_SIMPLE_FS_GUID, (void **)&fs)) || !fs) die("the disk this was started from has no file system the firmware can read");
    if (EFI_IS_ERR(fs->OpenVolume(fs, &root))) die("cannot open the system partition");
}
static EFI_FILE *open_file(const char *path) {
    CHAR16 w[64]; EFI_FILE *f = 0;
    if (EFI_IS_ERR(root->Open(root, &f, ucs(path, w), EFI_FILE_MODE_READ, 0))) return 0;
    return f;
}
static UINT64 file_size(EFI_FILE *f) {
    static UINT8 buf[512]; UINTN sz = sizeof buf;
    if (EFI_IS_ERR(f->GetInfo(f, &EFI_FILE_INFO_GUID, &sz, buf))) return 0;
    return ((EFI_FILE_INFO *)buf)->FileSize;
}

static void load_cfg(void) {                                          /* \MINIWIN\BOOT.CFG: "base=<sector> id=<number>" (decimal), written by tools/mk_uefi_disk.py */
    EFI_FILE *f = open_file("\\MINIWIN\\BOOT.CFG");
    if (!f) { say("[MiniWin UEFI] no BOOT.CFG: the kernel will look for an installation at sector 0\n"); return; }
    static char t[256]; UINTN n = sizeof t - 1;
    if (EFI_IS_ERR(f->Read(f, &n, t))) n = 0;
    t[n] = 0; f->Close(f);
    for (UINTN i = 0; i < n; i++) {
        const char *key = 0; u32 *dst = 0;
        if (t[i] == 'b' && t[i + 1] == 'a' && t[i + 2] == 's' && t[i + 3] == 'e' && t[i + 4] == '=') { key = "base"; dst = &bi.vol_base; i += 5; }
        else if (t[i] == 'i' && t[i + 1] == 'd' && t[i + 2] == '=') { key = "id"; dst = &bi.vol_id; i += 3; }
        else if (t[i] == 'p' && t[i + 1] == 'o' && t[i + 2] == 'i' && t[i + 3] == 's' && t[i + 4] == 'o' && t[i + 5] == 'n' && t[i + 6] == '=') { key = "poison"; dst = &bi.flags; i += 7; }
        if (!key) continue;
        u32 v = 0; while (t[i] >= '0' && t[i] <= '9') v = v * 10u + (u32)(t[i++] - '0');
        if (dst == &bi.flags) { poison_ram = v != 0; continue; }
        *dst = v;
    }
    say("[MiniWin UEFI] volume at sector "); say_hex(bi.vol_base); say(", install id "); say_hex(bi.vol_id); say("\n");
}

static EFI_STATUS get_map(UINTN *key, UINTN *dsz, UINTN *total);
static void load_kernel(void) {
    EFI_FILE *f = open_file("\\MINIWIN\\KERNEL.BIN");
    if (!f) die("\\MINIWIN\\KERNEL.BIN is not on the system partition");
    UINT64 size = file_size(f);
    if (!size || size > mw_kernel_max_bytes) die("KERNEL.BIN has a size that does not fit the kernel's region");
    UINT64 pages = (size + 4095) >> 12;
    /* The kernel's own address is usually NOT free yet: the firmware keeps its own data there until it lets go (OVMF's boot-services data starts at 9 MB). So the file is read
     * into any free pages now, and the arch's handoff copies it to its address after ExitBootServices. */
    EFI_PHYSICAL_ADDRESS at = 0;
    if (EFI_IS_ERR(BS->AllocatePages(AllocateAnyPages, EfiLoaderData, pages, &at))) die("no memory to read the kernel into");
    if (at < mw_ram_start + mw_ram_min_bytes + 0x400000ull && at + (pages << 12) > mw_kernel_base) die("the kernel was read to where it has to run: out of luck with the memory map");
    UINTN n = (UINTN)size;
    if (EFI_IS_ERR(f->Read(f, &n, (void *)(UINTN)at)) || n != size) die("KERNEL.BIN could not be read");
    f->Close(f);
    bi.kernel_src = at; bi.kernel_base = mw_kernel_base; bi.kernel_size = size;
    say("[MiniWin UEFI] kernel "); say_hex(size); say(" bytes, to be placed at "); say_hex(mw_kernel_base); say("\n");
}

/* ---- the memory map ---- */
static int usable(UINT32 t) {                                         /* what the kernel may own once the boot services are gone (runtime services are never called, so only the firmware's DATA of them is spared) */
    return t == EfiConventionalMemory || t == EfiBootServicesCode || t == EfiBootServicesData || t == EfiLoaderCode || t == EfiLoaderData;
}
static int usable_at(const EFI_MEMORY_DESCRIPTOR *d) {              /* OVMF puts ACPI NVS (the firmware's S3 wake-up data) at 8 MB, in the middle of what the kernel's fixed regions need (0x100000..0xB00000). The kernel does not sleep (S3),\n * so it takes that memory; any other machine's NVS lies elsewhere and is left alone. */
    return usable(d->Type) || (d->Type == EfiACPIMemoryNVS && d->PhysicalStart < 0x1000000ull);
}
static EFI_STATUS get_map(UINTN *key, UINTN *dsz, UINTN *total) {
    UINT32 ver; UINTN sz = sizeof memmap_buf;
    EFI_STATUS s = BS->GetMemoryMap(&sz, (EFI_MEMORY_DESCRIPTOR *)memmap_buf, key, dsz, &ver);
    *total = sz; return s;
}
static void measure_ram(UINTN total, UINTN dsz, int verbose) {                     /* the contiguous usable run that starts at mw_ram_start: that is the RAM the kernel's fixed regions and heap live in */
    UINT64 cur = mw_ram_start; int grew = 1;
    while (grew) {
        grew = 0;
        for (UINTN off = 0; off + dsz <= total; off += dsz) {
            const EFI_MEMORY_DESCRIPTOR *d = (const EFI_MEMORY_DESCRIPTOR *)(memmap_buf + off);
            UINT64 s = d->PhysicalStart, e = s + (d->NumberOfPages << 12);
            if (usable_at(d) && s <= cur && e > cur) { cur = e; grew = 1; }
        }
    }
    bi.ram_base = mw_ram_start; bi.ram_top = cur;
    if (verbose) { say("[MiniWin UEFI] RAM from "); say_hex(mw_ram_start); say(" to "); say_hex(cur); say("\n"); }
    if (cur - mw_ram_start < mw_ram_min_bytes) die("not enough contiguous RAM for the kernel and its heap");
}

/* A real machine does not hand the kernel RAM full of zeros; QEMU does, and a kernel tested only there can come to depend on it without anyone noticing. With `poison=1` in BOOT.CFG the loader fills every page the
 * firmware reports as free (EfiConventionalMemory, inside the range the kernel will own) with 0xA5 -- before the boot services end, so nothing in use is touched. A kernel that works after that does not assume
 * its memory starts out zero. (Memory the firmware has used, and the kernel's own region, keep what they had: the kernel clears its .bss itself.) */
static void poison_free_ram(UINTN total, UINTN dsz) {
    UINT64 filled = 0;
    for (UINTN off = 0; off + dsz <= total; off += dsz) {
        const EFI_MEMORY_DESCRIPTOR *d = (const EFI_MEMORY_DESCRIPTOR *)(memmap_buf + off);
        if (d->Type != EfiConventionalMemory) continue;
        UINT64 s = d->PhysicalStart, e = s + (d->NumberOfPages << 12);
        if (s < mw_ram_start) s = mw_ram_start;
        if (e > bi.ram_top) e = bi.ram_top;
        for (UINT64 a = s; a + 8 <= e; a += 8) *(volatile UINT64 *)(UINTN)a = 0xA5A5A5A5A5A5A5A5ull;
        if (e > s) filled += e - s;
    }
    bi.flags |= 1;
    say("[MiniWin UEFI] poison: "); say_hex(filled >> 20); say(" MB of free RAM filled with 0xA5\n");
}

static void find_acpi(void) {
    for (UINTN i = 0; i < ST->NumberOfTableEntries; i++) {
        const EFI_GUID *g = &ST->ConfigurationTable[i].VendorGuid;
        const UINT8 *a = (const UINT8 *)g, *b = (const UINT8 *)&EFI_ACPI20_GUID; int same = 1;
        for (int k = 0; k < 16; k++) if (a[k] != b[k]) same = 0;
        if (same) { bi.acpi_rsdp = (UINT64)(UINTN)ST->ConfigurationTable[i].VendorTable; break; }
    }
}

EFI_STATUS efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *st) {
    ST = st; BS = st->BootServices;
    BS->SetWatchdogTimer(0, 0, 0, 0);                                  /* the firmware resets the machine after 5 minutes unless told not to: the kernel runs far longer than that */
    say("\n[MiniWin UEFI] MiniWin 1.1-alpha-15 boot loader\n");
    if ((UINT64)(UINTN)image > 0xFFFFFFFFull) say("[MiniWin UEFI] note: the loader lives above 4 GB\n");
    bi.magic = MW_BOOTINFO_MAGIC; bi.version = 1; bi.size = (u32)sizeof bi;
    pick_mode();
    open_root(image);
    load_cfg();
    load_kernel();
    find_acpi();
    UINTN key, dsz, total;
    if (EFI_IS_ERR(get_map(&key, &dsz, &total))) die("cannot read the memory map");
    measure_ram(total, dsz, 1);                                        /* (this one talks; the ones below must not: printing can change the map and spoil the key) */
    if (poison_ram) poison_free_ram(total, dsz);
    say("[MiniWin UEFI] leaving the boot services\n");
    for (int tries = 0; tries < 8; tries++) {                          /* the map changes when the firmware allocates: ask again until ExitBootServices accepts the key */
        if (EFI_IS_ERR(get_map(&key, &dsz, &total))) die("cannot read the memory map");
        measure_ram(total, dsz, 0);
        if (!EFI_IS_ERR(BS->ExitBootServices(image, key))) { ST = 0; mw_handoff(&bi); }
    }
    die("the firmware would not let go of the machine (ExitBootServices)");
    return 1;
}
