/* SPDX-License-Identifier: GPL-3.0-only */
/* boot.c -- the definitions of platform/pc/firmware/boot.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "platform/pc/firmware/boot.h"
#include "apps/web/ctx.h"
#include "apps/installer.h"
#include "apps/minifiles.h"
#include "apps/notepad/file_menu.h"
#include "apps/notepad/windows.h"
#include "apps/startmenu_add.h"
#include "arch/i386/irq/fatal.h"
#include "arch/i386/mm/memmap.h"
#include "arch/i386/mm/paging.h"
#include "drivers/bus/pci/pci.h"
#include "drivers/bus/usb/core.h"
#include "drivers/console/vga.h"
#include "drivers/input/keyboard.h"
#include "drivers/input/mouse.h"
#include "drivers/net/e1000.h"
#include "drivers/net/rtl8139.h"
#include "drivers/serial/serial.h"
#include "drivers/storage/blk.h"
#include "drivers/storage/live.h"
#include "drivers/storage/storage.h"
#include "drivers/timer/rtc.h"
#include "fs/mwfs/fs.h"
#include "fs/mwfs/mwfs.h"
#include "gfx/font/fontpack.h"
#include "kernel/core/sysinfo.h"
#include "kernel/syscall/mwp.h"
#include "kernel/syscall/mwp_api2.h"
#include "kernel/types.h"
#include "mm/heap/mm.h"
#include "net/core/net_stack.h"
#include "net/core/netclock.h"
#include "net/tls/tls.h"
#include "sdk/include/mwp_abi.h"
#include "ui/icons.h"
#include "ui/scroll_targets.h"
#include "ui/startmenu.h"
#include "ui/window.h"
#include "platform/acpi/tables.h"
#include "kernel/bootinfo.h"
#ifdef MW_AARCH64
#include "arch/aarch64/boot/platform.h"
extern const mw_bootinfo_t *mw_bootinfo;
#endif

/* Where the firmware put the ACPI root pointer: the UEFI loader's boot information has it (include/kernel/bootinfo.h); a BIOS boot has none (0: acpi_tables_init() scans the BIOS areas). */
static u64 mw_boot_rsdp(void) {
#if defined(MW_AARCH64)
    return mw_bootinfo && mw_bootinfo->magic == MW_BOOTINFO_MAGIC ? mw_bootinfo->acpi_rsdp : 0;
#elif defined(MW_X86_64)
    const mw_bootinfo_t *b = (const mw_bootinfo_t *)(unsigned long)MW_BOOTINFO_ADDR;
    return b->magic == MW_BOOTINFO_MAGIC ? b->acpi_rsdp : 0;
#else
    return 0;
#endif
}

/* The three biggest tables were static arrays (58 KB of the 125 KB .bss, in the 640 KB of conventional memory the kernel shares with its
 * stack). They live on the heap now, allocated before anything can use them. */
static void boot_heap_init(void) {
    notepads = (notepad_t *)kzalloc(sizeof(notepad_t) * NOTEPAD_MAX);
    tls_conn_p = (tls_conn_t *)kzalloc(sizeof(tls_conn_t));
    sm_ent   = (sm_ent_t (*)[SM_MAXE])kzalloc(sizeof(sm_ent_t) * SM_LEVELS * SM_MAXE);      /* the Programs flyouts (ui/startmenu.h) */
    ins_rows = (ins_row_t *)kzalloc(sizeof(ins_row_t) * INS_MAX_ROWS);                        /* the INSTALL window (apps/installer.h) */
    sma_prog = (sma_prog_t *)kzalloc(sizeof(sma_prog_t) * SMA_ROWS);                          /* the Add... wizard (apps/startmenu_add.h) */
    sma_dir  = (sma_dir_t *)kzalloc(sizeof(sma_dir_t) * SMA_ROWS);
    if (!notepads || !tls_conn_p) {
        const char *const msg[] = { "MiniWin has stopped.", "", "ERROR MW-K02 NO_HEAP", "", "The kernel heap could not hold its start-up tables." };
        fatal_screen(msg, 5);
    }
}

void kernel_boot(void) {
    /* Serial first, before anything else touches the framebuffer --
     * if the memory-safety check just below ever fails, this is the
     * only way left to say why, since writing to backbuf at that point
     * is exactly the unsafe operation being guarded against. */
    serial_init();
    sysinfo_probe();             /* CPUID / TSC availability, before anything reads the TSC */
    idt_init();                  /* from here a CPU exception shows a named error screen instead of resetting the machine */
#ifdef MW_TEST_FAULT             /* test builds only (EXTRA_CFLAGS=-DMW_TEST_FAULT): provoke vector 6 to see the screen */
    __asm__ volatile ("ud2");
#endif

    /* (The Korean font is loaded from the font pack further down, once the disk and the heap are up: src/gfx/font/fontpack.h.) */

    /* The PCI bus has to be known before the disk is: the BIOS may have booted us from an AHCI SATA disk (or, later, a SCSI
     * controller), and those are PCI devices the storage layer finds through this list. (It also dumps every device over
     * serial, which is how real hardware IDs get confirmed before a driver is written against them.) */
    /* ACPI first (1.1-alpha-15-y): what the firmware says about the machine -- where the interrupt controllers, the PCI configuration window and the clocks are -- is read before anything uses a default. */
    acpi_tables_init(mw_boot_rsdp());
    mw_timebase_init();          /* a clock from what the tables say the machine has (HPET, PM timer, the ARM counter), checked to count: delays and time limits use it from here on */
#ifdef MW_AARCH64
    a64_platform_init();         /* the UART, ECAM window, GIC and timer interrupt the tables describe (platform.c); QEMU virt's values for what they do not */
#endif
    pci_scan();

    /* Where does THIS installation live? The boot loader left two numbers at fixed low addresses (src/arch/i386/boot/boot.asm):
     * the sector this installation starts at, and its install id. A stock image has both 0 and owns the primary
     * master; one placed by os-inst may sit in a partition and/or on another IDE position, so find the disk that
     * carries our id. This has to run before anything reads the disk (icons, files) -- every ata_read_sector()
     * from here on is relative to this base on this device. */
    st_boot_locate(boot_info_u32(0x0504), boot_info_u32(0x0508));
    serial_puts("[BOOT] installation base LBA ");
    serial_put_dec(blk_boot_base);
    serial_puts(" on ");
    serial_puts(st_type_names[blk_type_of(blk_boot_dev)]);
    serial_put_dec((u32)(blk_boot_dev - blk_first_of(blk_type_of(blk_boot_dev))) + 1);
    serial_putc('\n');

    vga_init_display();

    /* The truecolor backbuffer lives at a fixed physical address well
     * above 1MB (see vga.h's VGA_BACKBUF_PHYS_ADDR) rather than in this
     * kernel's own .bss, because it's simply too big (1.2MB) to fit
     * there. That address is only real, usable RAM if the machine
     * actually has enough memory -- checked here against
     * src/arch/i386/boot/stage2.asm's own INT15h/E801h probe, rather than assumed,
     * before this kernel ever writes a single pixel through it. A
     * machine that fails this check gets a clear reason over serial
     * and a clean halt instead of silent memory corruption. */
    if (!vga_verify_memory_safe()) {
        char need[12], have[12];
        fatal_hex(need, VGA_MIN_RAM_KB / 1024, 2); fatal_hex(have, boot_info_u32(0x9200) / 1024, 4);
        char l3[64] = "need at least 0x", l4[64] = "the BIOS reported 0x";
        fatal_cat(l3, 64, need); fatal_cat(l3, 64, " MB (hex), see vga.h"); fatal_cat(l4, 64, have); fatal_cat(l4, 64, " MB (hex)");
        const char *const msg[] = { "MiniWin has stopped.", "", "ERROR MW-K01 NOT_ENOUGH_RAM", l3, l4,
                                    "", "Give the machine more memory (64 MB is enough)." };
        fatal_screen(msg, 7);
    }
    mm_init_boot();
    boot_heap_init();
    web_ctx_init();                                  /* the state a new MiniWeb window starts from (apps/web/ctx.c) -- taken before MiniWeb has run */
    if (!st_boot_found) live_try();   /* no disk on any bus carries our boot sector: are we a live disc? then run from a RAM copy of it (src/drivers/storage/live.h) */
    /* (This must come BEFORE the font pack is read: on a live disc the system area is only reachable through the RAM copy live_try() sets up --
     * until alpha-14 the font was read first, from an ATA disk that is not there, and a live boot had no Hangul.) */
    /* The Korean font: face 0 of the font pack (src/gfx/font/fontpack.h), into MW_KFONT_ADDR, before the first frame. A failure costs the
     * Hangul glyphs only (blank): say so over serial and carry on rather than refuse to boot a machine whose only problem is a font. */
    serial_puts(fontpack_boot() ? "[BOOT] Korean font loaded from the font pack and verified\n" : "[BOOT] WARNING: Korean font missing or damaged in the font pack\n");   /* the big tables that used to be static: Notepad windows, MiniFiles rows, the TLS connection (frees ~58 KB of .bss) */
    paging_init();      /* identity map with a null page, a read-only kernel image and guard pages; 0 = left off (the kernel runs as before) */     /* everything above the last fixed region (0x900000 up) becomes pages + a heap; a failure only means kmalloc() returns 0 */
    serial_puts("[BOOT] video mode "); serial_put_dec((u32)VGA_WIDTH); serial_puts("x"); serial_put_dec((u32)VGA_HEIGHT); serial_puts(", "); serial_put_dec((u32)vga_bpp); serial_puts(" bits per pixel\n");
    if (!vga_color_layout_is_standard()) {
        /* Every real 32bpp direct-color VBE implementation this kernel
         * has ever encountered uses the same red=16/green=8/blue=0 bit
         * layout every COL_* constant assumes -- see vga.h's own
         * comment on vga_color_layout_is_standard(). A machine that
         * genuinely differs would render every color wrong in a way
         * that's much harder to diagnose from a garbled screen than
         * from this one clear line over serial. */
        const char *const msg[] = { "MiniWin has stopped.", "", "ERROR MW-K02 VBE_PIXEL_FORMAT_UNSUPPORTED",
                                    "the video mode's colour channels are not in the",
                                    "standard red-green-blue order this kernel uses.",
                                    "", "See docs/en/dev/BOOT-PROCESS.md." };
        fatal_screen(msg, 7);
    }

    /* Fills in the fixed-address syscall table loadable .mwp programs
     * call into -- see src/kernel/syscall/mwp.h's own top-of-file comment for why
     * this has to happen before anything could possibly `run` one. Must
     * come after vga_init_display() (the table's draw_ and present
     * entries point at framebuffer-touching functions), but otherwise has no
     * ordering dependency on anything else in this init sequence. */
    icon_cache_init();
    mwp_init();
    mwp_syscalls.key_poll = keyboard_poll_key;
    mwp_api2_init();                      /* ABI version 2: memory, files, time, mouse, icons, widgets */

    mouse_init();
    sb_register_all();           /* which windows have scroll bars (ui/scroll_targets.h) */
    usb_init();                  /* USB host controllers + HID keyboards/mice (src/drivers/bus/usb/) */

    /* If a supported NIC is present, bring the whole network stack up:
     * ARP cache, IPv4, ICMP, UDP, and a DHCP client that goes and asks
     * whatever network we're plugged into for a real address -- no more
     * hardcoding 10.0.2.15 and hoping the guest is always QEMU SLIRP.
     * Only one NIC is ever "active" (see nic.h) -- try RTL8139 first,
     * then e1000, whichever one QEMU (or real hardware) actually
     * presented on the PCI bus. */
    sysinfo_boot_s = net_wall_seconds();          /* uptime reference for `fetch` */
    if (rtl8139_init() || e1000_init()) {
        net_stack_init();
    }

    /* The root filesystem "/" (MWFS, src/fs/mwfs/mwfs.h): mounted from the tail of the installation, then the slot indexes
     * the desktop, Notepad and MiniFiles use are filled from /docs and /progs. If it cannot be mounted the desktop still
     * comes up -- just with no documents -- and the shell says why. */
    mwfs_clock_fn = rtc_dos_stamp;               /* files and folders made from now on carry their modified time */
    if (fs_boot_mount() != MWFS_OK) serial_puts("[FS] root volume not mounted\n");
    fs_rescan_docs();
    fs_rescan_progs();

    /* Check for previously-saved files on disk (real, persistent storage
     * via the ATA driver -- this survives across QEMU runs as long as the
     * disk image itself isn't rebuilt from scratch). */
    for (int slot = 0; slot < FS_MAX_FILES; slot++) {
        u32 loaded_len = 0;
        if (fs_check_slot(slot, &loaded_len)) {
            desktop_file_exists[slot] = 1;
            desktop_file_len[slot] = loaded_len;
        }
    }

    desktop_refresh_programs();                 /* the program shortcuts */

    /* Each of the NOTEPAD_MAX window slots gets its own cascaded default
     * position (each one nudged 16px right/down from the last) so that
     * opening several at once doesn't stack them in a single unreadable
     * pile -- and since position is stored per-slot and persists across
     * that slot's own opens/closes, this cascade only ever needs setting
     * up once, here, at boot. */
    for (int i = 0; i < NOTEPAD_MAX; i++) {
        int ox = WIN_DEFAULT_X + i * 16;
        int oy = WIN_DEFAULT_Y + i * 14;
        notepads[i].id = i;
        notepads[i].win.x = notepads[i].win.restore_x = ox;
        notepads[i].win.y = notepads[i].win.restore_y = oy;
        notepads[i].win.w = notepads[i].win.restore_w = WIN_DEFAULT_W;
        notepads[i].win.h = notepads[i].win.restore_h = WIN_DEFAULT_H;
        notepads[i].bound_slot = -1;
    }
    active_np = &notepads[0];

}

