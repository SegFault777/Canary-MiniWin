/* SPDX-License-Identifier: GPL-3.0-only */
/* terminal.c -- the definitions of apps/terminal.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "ui/desk.h"
#include "apps/terminal.h"
#include "apps/mwpm.h"
#include "apps/notepad/file_menu.h"
#include "apps/notepad/windows.h"
#include "apps/progwin.h"
#include "apps/shell_fs.h"
#include "apps/shell_part.h"
#include "arch/i386/mm/memmap.h"
#include "arch/i386/mm/paging.h"
#include "drivers/console/vga.h"
#include "drivers/storage/ahci.h"
#include "drivers/storage/ata.h"
#include "drivers/storage/blk.h"
#include "drivers/storage/fdc.h"
#include "drivers/storage/mpt.h"
#include "drivers/storage/nvme.h"
#include "drivers/storage/os_inst.h"
#include "drivers/storage/storage.h"
#include "drivers/timer/rtc.h"
#include "fs/mwfs/fs.h"
#include "fs/mwfs/mwfs.h"
#include "fs/vfs/vfs.h"
#include "gfx/font/font.h"
#include "gfx/font/font_ko.h"
#include "kernel/core/sysinfo.h"
#include "kernel/syscall/mwp.h"
#include "kernel/time/tz.h"
#include "kernel/types.h"
#include "kernel/version.h"
#include "lib/lang/lang.h"
#include "lib/string/util.h"
#include "mm/heap/mm.h"
#include "net/core/net.h"
#include "net/core/netclock.h"
#include "net/tls/tls.h"
#include "security/crypto/sha256.h"
#include "ui/clipboard.h"
#include "ui/clock.h"
#include "ui/compose.h"
#include "ui/icon16.h"
#include "ui/menubar.h"
#include "ui/scrollbar.h"
#include "ui/textfield.h"
#include "ui/theme.h"
#include "ui/widgets.h"
#include "ui/window.h"

int term_visible_rows(void);                  /* geometry: defined with the window's other geometry below */

int term_vis_cols(void);

int term_wrap_cols(void);

void term_print_wrapped(const char *text, int indent);   /* defined further down; wraps to the window's current width */

/* One line of scrollback, fixed-width and NUL-terminated -- plain
 * ASCII only (same as the URL bar; see MINIWEB.mwp's own reasoning for why
 * user-typed command-line text doesn't route through the Hangul IME).
 * A ring buffer (term_scroll_head wraps around TERM_SCROLLBACK_ROWS)
 * rather than a growable log -- the ring itself is one kmalloc'd block, allocated by the first line that is printed. */
term_t terms[TERM_MAX];                     /* all zero: no scrollback yet, no session (term_state_reset() sets the few things that are not zero) */

static void term_str_copy(char *d, const char *s, u32 cap) { u32 i = 0; while (s[i] && i + 1 < cap) { d[i] = s[i]; i++; } d[i] = 0; }

/* The scrollback and everything else of the active shell, as it is when nobody has used it: the heap the old session had is given back. */
static void term_state_reset(void) {
    if (term_sb) { kfree(term_sb); term_sb = 0; }
    if (term_sb_pa) { kfree(term_sb_pa); term_sb_pa = 0; }
    term_scroll_count = 0; term_scroll_head = 0; term_scroll_off = 0; term_hscroll = 0;
    term_input_buf[0] = 0; term_input_len = 0; term_input_focused = 0;
    for (u32 i = 0; i < sizeof term_input_tf; i++) ((u8 *)&term_input_tf)[i] = 0;
    term_pw_mode = TP_NONE; term_pw_first[0] = 0; term_is_root = 0; term_session_on = 0;
    term_inst_pending = 0; term_inst_progress_head = -1; term_inst_last_pct = 0xFFFFFFFFu;
    term_str_copy(term_cwd, "/", sizeof term_cwd);
}

static int term_sb_ensure(void) {
    if (!term_sb) {
        term_sb = (char (*)[TERM_COLS + 1])kzalloc((u32)TERM_SCROLLBACK_ROWS * (TERM_COLS + 1));
        term_sb_pa = (u8 *)kzalloc((u32)TERM_SCROLLBACK_ROWS * 2);                  /* (without it the prompts are just not coloured) */
    }
    return term_sb != 0;
}

void term_input_sync(void) { term_input_len = tf_len(term_input_buf); }   /* tf_key() calls this after every change */

/* Appends one line to the scrollback ring buffer, truncating at
 * TERM_COLS if it's too long to fit a row rather than wrapping it --
 * simpler than word-wrap, and every message this file actually prints
 * was written short enough not to need it. */
void term_print(const char *s) {
    if (!term_sb_ensure()) return;
    char *row = term_scrollback[term_scroll_head];
    u32 i = 0;
    while (s[i] && i < TERM_COLS) { row[i] = s[i]; i++; }
    row[i] = 0;
    if (term_sb_pa) { term_sb_pa[2 * term_scroll_head] = 0; term_sb_pa[2 * term_scroll_head + 1] = 0; }       /* an ordinary row: no coloured prompt in it */
    term_scroll_head = (term_scroll_head + 1) % TERM_SCROLLBACK_ROWS;
    if (term_scroll_count < TERM_SCROLLBACK_ROWS) term_scroll_count++;
    term_scroll_off = 0; term_hscroll = 0;
}

void term_print_prompt(const char *line, int n1, int n2) {
    term_print(line);
    if (!term_sb || !term_sb_pa || n1 <= 0 || n1 > 255 || n2 < 0 || n2 > 255) return;
    int row = (term_scroll_head + TERM_SCROLLBACK_ROWS - 1) % TERM_SCROLLBACK_ROWS;       /* the row term_print just wrote */
    term_sb_pa[2 * row] = (u8)n1; term_sb_pa[2 * row + 1] = (u8)n2;
}

/* The longest line the scrollback holds (what the horizontal bar scrolls across). Scans only the rows that exist; lines are
 * short, so this is a few thousand byte reads -- nothing next to drawing one frame. */
int term_max_len(void) {
    if (!term_sb) return 0;
    int best = 0;
    for (int r = 0; r < term_scroll_count; r++) { int n = 0; const char *p = term_sb[r]; while (p[n]) n++; if (n > best) best = n; }
    return best;
}

/* Up/Down: move the view by `d` rows (positive = back in time), clamped to what exists. */
void term_scroll_by(int d) {
    int max_off = term_scroll_count - term_visible_rows();
    if (max_off < 0) max_off = 0;
    term_scroll_off += d;
    if (term_scroll_off < 0) term_scroll_off = 0;
    if (term_scroll_off > max_off) term_scroll_off = max_off;
}

static void term_print_blank(void) { term_print(""); }

/* Splits the input line into up to 5 whitespace-separated tokens (a "double-quoted" token may contain spaces)
 * in-place-ish (writes into caller-owned buffers) -- every command
 * here takes at most one argument (a name), so this never needed to
 * be a real argv[]/argc parser. Returns the token count. */
static int term_tokenize(const char *s, char tokens[5][TERM_INPUT_MAXLEN + 1]) {
    int count = 0;
    u32 i = 0;
    while (count < 5) {
        while (s[i] == ' ') i++;
        if (!s[i]) break;
        u32 j = 0;
        if (s[i] == '"') {                                  /* "DOC (1).txt": a quoted token may hold spaces */
            i++;
            while (s[i] && s[i] != '"' && j < TERM_INPUT_MAXLEN) tokens[count][j++] = s[i++];
            if (s[i] == '"') i++;
        } else {
            while (s[i] && s[i] != ' ' && j < TERM_INPUT_MAXLEN) tokens[count][j++] = s[i++];
        }
        tokens[count][j] = 0;
        count++;
    }
    return count;
}

int term_streq(const char *a, const char *b) {
    int i = 0;
    for (; a[i] && b[i]; i++) if (a[i] != b[i]) return 0;
    return a[i] == b[i];
}

/* ? -- lists every command with a one-line description. Kept as one
 * function (rather than, say, a table both `?` and a future
 * autocomplete could share) because nothing else in this file needs
 * that table yet, and building it speculatively would just be dead
 * weight -- see this project's general house style on not
 * pre-building things only one caller needs. */
/* Does the typed word match one of the space-separated names? (Unix name first, then the Windows one, then MiniWin's own.) */
static int term_cmd_is(const char *typed, const char *names) {
    u32 i = 0;
    while (names[i]) {
        char word[24]; u32 w = 0;
        while (names[i] && names[i] != ' ' && w < sizeof(word) - 1) word[w++] = names[i++];
        word[w] = 0;
        while (names[i] == ' ') i++;
        if (term_streq(typed, word)) return 1;
    }
    return 0;
}

void term_pw_hex(char *o, const u8 *b, int n) {
    static const char h[] = "0123456789abcdef";
    for (int i = 0; i < n; i++) { o[2 * i] = h[b[i] >> 4]; o[2 * i + 1] = h[b[i] & 15]; }
}

int term_pw_unhex(const char *s, u8 *b, int n) {
    for (int i = 0; i < n; i++) {
        int v[2];
        for (int k = 0; k < 2; k++) { char c = s[2 * i + k]; v[k] = c >= '0' && c <= '9' ? c - '0' : (c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1); if (v[k] < 0) return 0; }
        b[i] = (u8)(v[0] << 4 | v[1]);
    }
    return 1;
}

void term_pw_hash(const u8 salt[16], const char *passwd, u8 out[32]) {
    u32 pl = 0; while (passwd[pl]) pl++;
    sha256_ctx_t c;
    sha256_init(&c); sha256_update(&c, salt, 16); sha256_update(&c, (const u8 *)passwd, pl); sha256_final(&c, out);
    for (int r = 1; r < 1000; r++) {                      /* stretching: a guess costs 1000 hashes instead of one */
        sha256_init(&c); sha256_update(&c, out, 32); sha256_update(&c, salt, 16); sha256_update(&c, (const u8 *)passwd, pl); sha256_final(&c, out);
    }
}

static int term_pw_load(u8 salt[16], u8 hash[32]) {       /* 1 when a well-formed password file exists */
    u8 buf[128]; u32 len = 0;
    if (vfs_read(TERM_PW_FILE, buf, sizeof buf, &len, 0) != MWFS_OK || len < 96) return 0;
    return term_pw_unhex((const char *)buf, salt, 16) && term_pw_unhex((const char *)buf + 32, hash, 32);
}

static int term_pw_is_set(void) { u8 s[16], h[32]; return term_pw_load(s, h); }

static int term_pw_check(const char *passwd) {
    u8 salt[16], want[32], got[32];
    if (!term_pw_load(salt, want)) return 0;
    term_pw_hash(salt, passwd, got);
    u8 diff = 0; for (int i = 0; i < 32; i++) diff |= (u8)(want[i] ^ got[i]);           /* no early exit */
    return diff == 0;
}

static int term_pw_store(const char *passwd) {
    u8 salt[16], h[32]; char file[96];
    tls_rng_mix_hw(); tls_rng_bytes(salt, 16);
    term_pw_hash(salt, passwd, h);
    term_pw_hex(file, salt, 16); term_pw_hex(file + 32, h, 32);
    int was = vfs_priv; vfs_priv = 1;                      /* /etc is a system directory; choosing the first root password is how one gets in */
    int ok = vfs_write(TERM_PW_FILE, (const u8 *)file, 96, 0) == MWFS_OK;
    vfs_priv = was;
    return ok;
}

void term_session_end(void) {                      /* the window was closed (of the active shell): the session is over, and so is its scrollback */
    term_state_reset();
}

const char *term_open_new(void) {
    for (int i = 0; i < TERM_MAX; i++)
        if (!term_wins[i].open) {
            term_sel = i;                              /* the new one is the active one */
            term_state_reset();                        /* a session of its own: it starts as a user, its own directory, nothing on the screen */
            term_win.open = 1; term_win.minimized = 0;
            win_z_raise(term_id());
            return t(STR_TERMINAL_OPENED);
        }
    if (win_is_minimized(term_id())) win_restore(term_id());
    win_z_raise(term_id());                            /* every one is open: show the one we were in */
    return "All MiniShell windows are open (the limit is 4).";
}

static char prefill[TERM_INPUT_MAXLEN + 1];
static int prefill_to = -1;                   /* which shell is owed it */
static void term_prefill_give(void) {
    if (prefill_to != term_sel || !term_session_on || term_pw_mode != TP_NONE) return;
    for (term_input_len = 0; prefill[term_input_len]; term_input_len++) term_input_buf[term_input_len] = prefill[term_input_len];
    term_input_buf[term_input_len] = 0;
    term_input_focused = 1; prefill_to = -1;
    term_input_sync();
}
void term_prefill(const char *cmd, const char *arg) {
    u32 n = 0;
    for (u32 i = 0; cmd[i] && n < TERM_INPUT_MAXLEN; i++) prefill[n++] = cmd[i];
    for (u32 i = 0; arg[i] && n < TERM_INPUT_MAXLEN; i++) prefill[n++] = arg[i];
    prefill[n] = 0; prefill_to = term_sel;
    term_input_focused = 1;                                           /* the user types next: a password first, or the rest of the line */
    term_prefill_give();
}

void term_pick_for_shell(void) {
    if (term_win.open) { if (term_win.minimized) win_restore(term_id()); win_z_raise(term_id()); return; }         /* the active one */
    for (int i = z_count - 1; i >= 0; i--)                                                                       /* else the one in front */
        if (TERM_IS(z_order[i]) && win_is_open(z_order[i])) { term_select(z_order[i]); if (term_win.minimized) win_restore(term_id()); win_z_raise(term_id()); return; }
    term_open_new();
}

int term_any_inst_pending(void) {
    for (int i = 0; i < TERM_MAX; i++) if (terms[i].inst_pending) return 1;
    return 0;
}

static void term_session_begin(void) {                    /* the first frame of a new session */
    term_session_on = 1; term_is_root = 0; term_pw_mode = TP_NONE;
    if (!term_pw_is_set()) {
        term_print_wrapped("First start: there is no root password yet. Choose one for the root account; it is asked twice.", 0);
        term_pw_mode = TP_NEW;
    } else {
        term_print_wrapped("user session: type root for the root account", 0);
    }
}

/* Enter was pressed while the input line was asking for a password. The text is never echoed into the scrollback. */
static void term_pw_submit(void) {
    if (term_pw_mode == TP_NEW) {
        if (term_input_len == 0) { term_print("  a password cannot be empty"); }
        else { for (u32 i = 0; i <= term_input_len; i++) term_pw_first[i] = term_input_buf[i]; term_pw_mode = TP_CONFIRM; }
    } else if (term_pw_mode == TP_CONFIRM) {
        int same = 1; for (u32 i = 0; i <= term_input_len; i++) if (term_pw_first[i] != term_input_buf[i]) same = 0;
        if (!same || term_pw_first[term_input_len] != 0) { term_print("  the two do not match -- start again"); term_pw_mode = TP_NEW; }
        else {
            if (term_pw_store(term_input_buf)) term_print("  root password set. You are root.");
            else term_print_wrapped("The password could not be saved (is the disk full or read-only?). You are root for this session; the next one will ask again.", 2);
            term_is_root = 1; term_pw_mode = TP_NONE;
        }
        for (u32 i = 0; i < sizeof term_pw_first; i++) term_pw_first[i] = 0;
    } else {                                              /* TP_LOGIN */
        if (term_pw_check(term_input_buf)) { term_is_root = 1; term_print("  you are root now"); }
        else term_print("  wrong password");
        term_pw_mode = TP_NONE;
    }
    for (u32 i = 0; i < sizeof term_input_buf; i++) term_input_buf[i] = 0;
    term_input_len = 0;
}

static void term_cmd_help(void) {
    term_print("?          - show this list");
    term_print("root       - become the root account");
    term_print("user       - go back to the user account");
    term_print("whoami     - who you are: your name, or root");
    term_print("ls [dir]   - list a directory  (dir)");
    term_print("cd <dir>   - change directory (cd = /)");
    term_print("pwd        - show the current directory");
    term_print("mkdir <d>  - make a directory  (md)");
    term_print("touch <f>  - make an empty file");
    term_print("cat <file> - show a text file  (type)");
    term_print("cp <a> <b> - copy a file       (copy)");
    term_print("mv <a> <b> - move or rename    (move)");
    term_print("rm <path>  - delete a file or an empty");
    term_print("             directory (del <path>)");
    term_print("peek       - list saved documents");
    term_print("rd <n>     - read document n (see peek)");
    term_print("del <n>    - delete document n");
    term_print("apps       - list installed programs");
    term_print("ps         - the running programs (scheduler)");
    term_print("kill <id>  - end a running program");
    term_print("mwpm       - the package manager");
    term_print_wrapped("run <nm> [args] - run a program in a window (-f: full screen)", 0);
    term_print("tick       - show the time and date");
    term_print("fetch      - show system information");
    term_print("mem [test] - memory: RAM, pages, heap");
    term_print("part       - partitions (part ?)");
    term_print("lsusb      - list USB devices  (plug)");
    term_print("os-inst    - install MiniWin (os-inst ?)");
    term_print("clear      - clear this screen (cls)");
    term_print("reboot     - restart the machine");
    term_print("shutdown   - power off the machine");
    term_print("Up/Down keys scroll this screen");
}

/* peek -- lists the four document slots (src/fs/mwfs/fs.h), same slots
 * Notepad's own File > Save As dialog reads/writes. */
static void term_cmd_peek(void) {
    int any = 0;
    for (int i = 0; i < FS_MAX_FILES; i++) {
        u32 len;
        if (!fs_check_slot(i, &len)) continue;
        any = 1;
        char line[TERM_COLS + 1]; u32 l = 0;
        append_str(line, &l, sizeof(line), "  ");
        append_uint(line, &l, sizeof(line), i + 1);
        append_str(line, &l, sizeof(line), ": ");
        append_str(line, &l, sizeof(line), fs_doc_name(i));
        append_str(line, &l, sizeof(line), " (");
        append_uint(line, &l, sizeof(line), (int)len);
        append_str(line, &l, sizeof(line), " bytes)");
        term_print(line);
    }
    if (!any) term_print("  (no documents saved)");
}

static void term_cmd_read(const char *arg) {
    for (int i = 0; arg[i]; i++) if (arg[i] < '0' || arg[i] > '9') { term_cmd_cat(arg); return; }     /* not a number: a path */
    int n = 0;
    for (int i = 0; arg[i]; i++) {
        if (arg[i] < '0' || arg[i] > '9') { term_print("  bad slot number"); return; }
        n = n * 10 + (arg[i] - '0');
    }
    if (n < 1 || n > FS_MAX_FILES) { term_print("  no such document number (see peek)"); return; }
    int slot = n - 1;
    u32 len;
    if (!fs_check_slot(slot, &len)) { term_print("  that slot is empty"); return; }

    u8 *buf = (u8 *)MW_BSSX_TERMBUF;                 /* (evicted from .bss: memmap.h) */
    u32 got = 0;
    if (!fs_read_slot(slot, (char *)buf, FS_MAX_FILE_BYTES, &got)) { term_print("  read error: the file is damaged"); return; }
    char line[TERM_COLS + 1]; u32 l = 0;
    for (u32 i = 0; i < got; i++) {
        if (buf[i] == '\n' || l >= (u32)term_wrap_cols()) {
            line[l] = 0;
            term_print(line);
            l = 0;
            if (buf[i] == '\n') continue;
        }
        line[l++] = (char)buf[i];
    }
    if (l > 0) { line[l] = 0; term_print(line); }
}

static void term_cmd_del(const char *arg) {
    int n = 0;
    for (int i = 0; arg[i]; i++) {
        if (arg[i] < '0' || arg[i] > '9') { term_cmd_zap(arg); return; }       /* not a number: a path, like `rm` */
        n = n * 10 + (arg[i] - '0');
    }
    if (n < 1 || n > FS_MAX_FILES) { term_print("  no such document number (see peek)"); return; }
    int slot = n - 1;
    u32 len;
    if (!fs_check_slot(slot, &len)) { term_print("  that slot is empty"); return; }
    fs_delete_slot(slot);
    desktop_file_exists[slot] = 0;
    term_print("  deleted");
}

/* apps -- lists the four loadable-program slots (src/kernel/syscall/mwp.h /
 * src/fs/mwfs/fs.h's PROG_* constants). */
static void term_cmd_kill(const char *a) {
    u32 id = 0; int i = 0;
    while (a[i] >= '0' && a[i] <= '9' && i < 6) id = id * 10 + (u32)(a[i++] - '0');
    if (!i || a[i]) { term_print("  usage: kill <id>   (ps shows the ids)"); return; }
    char name[24]; const char *why = pw_kill(id, name, sizeof name);
    char v[TERM_COLS + 1]; u32 l = 0;
    if (why) { term_print(why); return; }
    append_str(v, &l, sizeof(v), "ended "); append_str(v, &l, sizeof(v), name); term_print(v);
}

static void term_cmd_apps(void) {
    int any = 0;
    for (int i = 0; i < PROG_MAX_SLOTS; i++) {
        u32 len; char name[PROG_NAME_MAXLEN];
        if (!prog_check_slot(i, &len, 0, name)) continue;
        any = 1;
        char line[TERM_COLS + 1]; u32 l = 0;
        append_str(line, &l, sizeof(line), "  ");
        append_str(line, &l, sizeof(line), name);
        append_str(line, &l, sizeof(line), " (");
        append_uint(line, &l, sizeof(line), (int)len);
        append_str(line, &l, sizeof(line), " bytes)");
        term_print(line);
    }
    if (!any) term_print("  (no programs installed)");
}

/* run <name> -- the whole reason Terminal exists: hands off to
 * src/kernel/syscall/mwp.h's mwp_run(), same loader GREETER.mwp was proven against.
 * Blocks the rest of the OS while the program runs, exactly like
 * mwp_run() always has -- there's no concurrent-programs concept here
 * (see mwp.h's own top-of-file comment), so control simply doesn't come
 * back to Terminal's own event loop until the program's entry function
 * returns on its own. */
static void term_cmd_run(const char *a1, const char *a2, const char *a3, const char *a4) {
    if (a1[0] && desk_open_app(a1)) return;                 /* NOTEPAD.mwp and the other built-in apps */
    int full = (a1[0] == '-' && (a1[1] == 'f' || a1[1] == 'F') && a1[2] == 0);     /* run -f NAME: the old way, the program takes the whole screen */
    const char *name = full ? a2 : a1;
    if (!name[0]) { term_print("  usage: run [-f] <name> [args]"); term_print("  (in a window; -f = full screen)"); return; }
    int slot = prog_find_by_name(name);
    if (slot < 0) { term_print("  no program by that name"); return; }
    char args[64]; u32 al = 0; args[0] = 0;                                         /* what follows the name, as one string for sys.args */
    const char *rest[3] = { full ? a3 : a2, full ? a4 : a3, full ? "" : a4 };
    for (int i = 0; i < 3; i++) {
        if (!rest[i][0]) continue;
        if (al) kstrcpy_append(args, &al, sizeof args, ' ');
        append_str(args, &al, sizeof args, rest[i]);
    }
    if (full && pg_enabled) {            /* with memory protection `run -f` is a ring-3 program too, it just has the whole screen */
        const char *note = 0;
        if (!pw_run_fullscreen(slot, prog_name_of(slot), args, &note)) { term_print(mwp_load_error ? mwp_load_error : "  failed to load or run"); return; }
        render_frame(-1, -1, 0);
        if (note) { char m[TERM_COLS + 1]; u32 l = 0; append_str(m, &l, sizeof(m), "  "); append_str(m, &l, sizeof(m), note); term_print(m); }
        return;
    }
    if (full) {
        if (pw_running()) { term_print("  close the program in the window first"); return; }
        if (!mwp_run(slot)) { term_print(mwp_load_error ? mwp_load_error : "  failed to load or run"); return; }
        /* The program ran and returned control here -- redraw immediately rather than waiting for the next main-loop tick, since
         * whatever the program drew (and presented) is still sitting in the backbuffer/front buffer over top of everything. */
        render_frame(-1, -1, 0);
        return;
    }
    const char *why = pw_launch_args(slot, prog_name_of(slot), args);
    if (why) { char m[TERM_COLS + 1]; u32 l = 0; append_str(m, &l, sizeof(m), "  "); append_str(m, &l, sizeof(m), why); term_print(m); return; }
    term_print("  started in a window");
}

/* tick -- current time and date, same rtc_read()/rtc_apply_offset()
 * pair the taskbar clock already polls every frame. */
static void term_cmd_tick(void) {
    rtc_time_t now;
    rtc_read(&now);
    rtc_time_t local = tz_local(now);
    char date_str[40];
    format_full_date(&local, date_str, sizeof(date_str));
    char line[TERM_COLS + 1]; u32 l = 0;
    append_str(line, &l, sizeof(line), "  ");
    append_str(line, &l, sizeof(line), date_str);
    term_print(line);
}

/* fetch -- OS name/version, screen mode, and disk-slot usage. Named
 * (and shaped, one-fact-per-line) after the neofetch/screenfetch
 * family of "here's what this machine is" tools, which is exactly what
 * this command is for -- just MiniWin-scaled: no CPU/GPU/package-count
 * detection to do when this whole OS IS the software stack. */
/* ---- fetch: a fastfetch-style summary. The Terminal is 40 columns wide, so no logo beside the text: key, then value. ---- */
static void term_fetch_kv(const char *key, const char *val) {
    char line[TERM_COLS + 1]; u32 l = 0;
    append_str(line, &l, sizeof(line), "  ");
    append_str(line, &l, sizeof(line), key);
    while (l < 11) line[l++] = ' ';
    line[l] = 0;
    append_str(line, &l, sizeof(line), val);
    term_print(line);
}

/* "a.b" for a size given in KB, in MiB with one decimal ("1.2", "16.0") */
static void term_fetch_mib(char *out, u32 *l, u32 cap, u32 kb) {
    u32 tenths = (kb * 10u + 512u) / 1024u;
    append_uint(out, l, cap, (int)(tenths / 10u));
    append_str(out, l, cap, ".");
    append_uint(out, l, cap, (int)(tenths % 10u));
}

/* mem -- what the memory manager (mm.h) has: the RAM the BIOS reported, the managed pages, the heap, and the call counters.
 * `mem test` allocates 64 blocks of mixed sizes, fills each with its own pattern, frees them in a scrambled order and walks the
 * heap -- a quick way to see on real hardware that the allocator works there too. */
static void term_kb_text(char *out, u32 cap, u32 kb) {
    u32 l = 0; out[0] = 0;
    if (kb >= 10240u) { append_uint(out, &l, cap, (int)(kb / 1024u)); append_str(out, &l, cap, " MB"); }
    else { append_uint(out, &l, cap, (int)kb); append_str(out, &l, cap, " KB"); }
}

static void term_cmd_mem(const char *arg) {
    char v[TERM_COLS + 1], t1[16], t2[16]; u32 l;
    (void)t2;
    mm_stats_t s; mm_stats(&s);
    if (arg[0] && term_streq(arg, "test")) {
        void *p[64]; u32 n[64]; int bad = 0, got = 0;
        for (int i = 0; i < 64; i++) {
            n[i] = 24u + (u32)i * 57u + (u32)((i * i) % 7) * 900u;
            p[i] = kmalloc(n[i]);
            if (!p[i]) continue;
            got++;
            for (u32 k = 0; k < n[i]; k++) ((u8 *)p[i])[k] = (u8)(i + 1);
        }
        for (int step = 0; step < 64; step++) {                 /* a fixed shuffle: 0, 37, 10, 47, ... */
            int i = (step * 37) % 64;
            if (!p[i]) continue;
            for (u32 k = 0; k < n[i]; k++) if (((u8 *)p[i])[k] != (u8)(i + 1)) { bad++; break; }
            if (!kfree(p[i])) bad++;
            p[i] = 0;
        }
        int problems = mm_check();
        l = 0; append_uint(v, &l, sizeof(v), got); append_str(v, &l, sizeof(v), "/64 blocks, ");
        append_uint(v, &l, sizeof(v), bad); append_str(v, &l, sizeof(v), " damaged, heap check: ");
        if (problems) { append_uint(v, &l, sizeof(v), problems); append_str(v, &l, sizeof(v), " problem(s)"); } else append_str(v, &l, sizeof(v), "ok");
        term_print(v);
        return;
    }
    u32 ram_kb = *(volatile u32 *)(unsigned long)MW_BIOS_RAMKB;
    term_kb_text(t1, sizeof t1, ram_kb);
    term_fetch_kv("RAM", t1);
    term_kb_text(t1, sizeof t1, s.total_pages * 4u);
    l = 0; append_str(v, &l, sizeof(v), t1); append_str(v, &l, sizeof(v), ", free "); append_uint(v, &l, sizeof(v), (int)(s.free_pages * 4u)); append_str(v, &l, sizeof(v), " KB");
    term_fetch_kv("Pages", v);
    term_kb_text(t1, sizeof t1, mm_largest_run_pages() * 4u);
    l = 0; append_str(v, &l, sizeof(v), "largest free run "); append_str(v, &l, sizeof(v), t1);
    term_fetch_kv("", v);
    {
        u32 any = 0;
        for (u32 i = MM_OWNER_PROG0; i < MM_OWNERS; i++) any += mm_owner_pages(i);
        if (any) {                                       /* who holds the pages: the kernel, and each program window that has some */
            term_kb_text(t1, sizeof t1, mm_owner_pages(MM_OWNER_KERNEL) * 4u);
            l = 0; append_str(v, &l, sizeof(v), "kernel "); append_str(v, &l, sizeof(v), t1);
            term_fetch_kv("Owners", v);
            for (u32 i = MM_OWNER_PROG0; i < MM_OWNERS; i++) {
                if (!mm_owner_pages(i)) continue;
                term_kb_text(t1, sizeof t1, mm_owner_pages(i) * 4u);
                l = 0; append_str(v, &l, sizeof(v), "window "); append_uint(v, &l, sizeof(v), (int)(i - MM_OWNER_PROG0 + 1)); append_str(v, &l, sizeof(v), " "); append_str(v, &l, sizeof(v), t1);
                term_fetch_kv("", v);
            }
        }
    }
    l = 0; append_uint(v, &l, sizeof(v), (int)s.heap_chunks); append_str(v, &l, sizeof(v), " chunk(s), ");
    term_kb_text(t1, sizeof t1, (s.heap_used + 1023u) / 1024u); append_str(v, &l, sizeof(v), t1); append_str(v, &l, sizeof(v), " used");
    term_fetch_kv("Heap", v);
    term_kb_text(t1, sizeof t1, s.heap_largest_free / 1024u);
    l = 0; append_str(v, &l, sizeof(v), "largest free block "); append_str(v, &l, sizeof(v), t1);
    term_fetch_kv("", v);
    l = 0; append_uint(v, &l, sizeof(v), (int)s.allocs); append_str(v, &l, sizeof(v), " allocs, "); append_uint(v, &l, sizeof(v), (int)s.frees);
    append_str(v, &l, sizeof(v), " frees, "); append_uint(v, &l, sizeof(v), (int)(s.bad_frees + s.failed_allocs)); append_str(v, &l, sizeof(v), " refused");
    term_fetch_kv("Calls", v);
    {
        char pgs[64]; u32 pl = 0; pgs[0] = 0;
        if (!pg_enabled) append_str(pgs, &pl, sizeof pgs, "off");
        else {
            append_str(pgs, &pl, sizeof pgs, "on, ");
            append_uint(pgs, &pl, sizeof pgs, (int)pg_ro_pages); append_str(pgs, &pl, sizeof pgs, " RO, "); append_uint(pgs, &pl, sizeof pgs, (int)pg_guards); append_str(pgs, &pl, sizeof pgs, " guards");
        }
        term_fetch_kv("Paging", pgs);
    }
    int problems = mm_check();
    term_fetch_kv("Check", problems ? "PROBLEMS FOUND" : "heap and pages consistent");
}

static void term_cmd_fetch(void) {
    char v[TERM_COLS + 1]; u32 l;
    term_print("  miniwin@terminal");
    term_print("  ----------------");
    term_fetch_kv("OS", "MiniWin " MW_VERSION " i386");
    term_fetch_kv("Codename", MW_CODENAME);

    u32 s = net_wall_elapsed(sysinfo_boot_s);
    l = 0;
    if (s >= 3600u) { append_uint(v, &l, sizeof(v), (int)(s / 3600u)); append_str(v, &l, sizeof(v), " h "); }
    if (s >= 60u) { append_uint(v, &l, sizeof(v), (int)((s / 60u) % 60u)); append_str(v, &l, sizeof(v), " min "); }
    append_uint(v, &l, sizeof(v), (int)(s % 60u)); append_str(v, &l, sizeof(v), " s");
    term_fetch_kv("Uptime", v);

    term_fetch_kv("Shell", "MiniShell.mwp");
    l = 0;
    append_uint(v, &l, sizeof(v), VGA_WIDTH); append_str(v, &l, sizeof(v), "x"); append_uint(v, &l, sizeof(v), VGA_HEIGHT);
    append_str(v, &l, sizeof(v), " truecolor");
    term_fetch_kv("Display", v);
    l = 0;
    append_str(v, &l, sizeof(v), TH_NAME); append_str(v, &l, sizeof(v), ", ");
    append_str(v, &l, sizeof(v), sys_language == LANG_KOREAN ? "Korean" : "English");
    term_fetch_kv("Theme", v);

    char cpu[49];
    sysinfo_cpu_name(cpu);
    {                                                   /* the brand string can be 40+ characters: two rows if needed */
        int n = 0; while (cpu[n]) n++;
        if (n <= 29) term_fetch_kv("CPU", cpu);
        else {
            char first[30]; int cut = 29;
            while (cut > 12 && cpu[cut] != ' ') cut--;
            for (int i = 0; i < cut; i++) first[i] = cpu[i];
            first[cut] = 0;
            term_fetch_kv("CPU", first);
            term_fetch_kv("", cpu + cut + (cpu[cut] == ' ' ? 1 : 0));
        }
    }
    l = 0;
    u32 mhz = sysinfo_cpu_mhz();
    if (mhz) { append_uint(v, &l, sizeof(v), (int)mhz); append_str(v, &l, sizeof(v), " MHz"); }
    else append_str(v, &l, sizeof(v), "speed unknown");
    int load = sysinfo_cpu_load();
    if (load >= 0) { append_str(v, &l, sizeof(v), ", load "); append_uint(v, &l, sizeof(v), load); append_str(v, &l, sizeof(v), "%"); }
    term_fetch_kv("", v);

    char gpu[40];
    sysinfo_gpu_name(gpu);
    term_fetch_kv("GPU", gpu);
    l = 0;
    u32 vram = sysinfo_vram_kb();
    u32 fb_kb = (u32)VGA_WIDTH * (u32)VGA_HEIGHT * 4u / 1024u;
    if (vram) { append_str(v, &l, sizeof(v), "VRAM "); term_fetch_mib(v, &l, sizeof(v), fb_kb); append_str(v, &l, sizeof(v), " / ");
                term_fetch_mib(v, &l, sizeof(v), vram); append_str(v, &l, sizeof(v), " MiB in use"); }
    else { append_str(v, &l, sizeof(v), "VRAM size unknown, "); term_fetch_mib(v, &l, sizeof(v), fb_kb); append_str(v, &l, sizeof(v), " MiB shown"); }
    term_fetch_kv("", v);

    l = 0;
    u32 ram = sysinfo_ram_kb();
    term_fetch_mib(v, &l, sizeof(v), sysinfo_ram_reserved_kb()); append_str(v, &l, sizeof(v), " reserved / ");
    if (ram) { term_fetch_mib(v, &l, sizeof(v), ram); append_str(v, &l, sizeof(v), " MiB"); } else append_str(v, &l, sizeof(v), "? MiB");
    term_fetch_kv("Memory", v);

    if (!st_scanned) st_scan();
    {
        int type = blk_type_of(blk_boot_dev);
        char id[16];
        if (blk_boot_dev == BLK_RAM_DEV) { id[0] = 'r'; id[1] = 'a'; id[2] = 'm'; id[3] = 0; }          /* a live boot: the disc image in RAM */
        else {
            st_format_id((st_type_t)type, (u32)(blk_boot_dev - blk_first_of(type)) + 1, 0, id);
            { int n = 0; while (id[n]) n++; id[n - 2] = 0; }
        }
        l = 0;
        append_str(v, &l, sizeof(v), id); append_str(v, &l, sizeof(v), " ");
        term_fetch_mib(v, &l, sizeof(v), st_devs[blk_boot_dev].sectors / 2u); append_str(v, &l, sizeof(v), " MiB (boot)");
        term_fetch_kv("Disk", v);
    }
    l = 0;
    if (net_cfg.ready) {
        u32 ip = net_cfg.my_ip;
        append_uint(v, &l, sizeof(v), (int)((ip >> 24) & 0xFF)); append_str(v, &l, sizeof(v), ".");
        append_uint(v, &l, sizeof(v), (int)((ip >> 16) & 0xFF)); append_str(v, &l, sizeof(v), ".");
        append_uint(v, &l, sizeof(v), (int)((ip >> 8) & 0xFF));  append_str(v, &l, sizeof(v), ".");
        append_uint(v, &l, sizeof(v), (int)(ip & 0xFF));
    } else append_str(v, &l, sizeof(v), "offline");
    term_fetch_kv("Network", v);

    int docs = 0;
    for (int i = 0; i < FS_MAX_FILES; i++) { u32 x; if (fs_check_slot(i, &x)) docs++; }
    int progs = 0;
    for (int i = 0; i < PROG_MAX_SLOTS; i++) { u32 x; if (prog_check_slot(i, &x, 0, 0)) progs++; }
    l = 0;
    append_uint(v, &l, sizeof(v), docs); append_str(v, &l, sizeof(v), "/"); append_uint(v, &l, sizeof(v), FS_MAX_FILES);
    append_str(v, &l, sizeof(v), " docs, ");
    append_uint(v, &l, sizeof(v), progs); append_str(v, &l, sizeof(v), "/"); append_uint(v, &l, sizeof(v), PROG_MAX_SLOTS);
    append_str(v, &l, sizeof(v), " programs");
    term_fetch_kv("Files", v);
}

static void term_cmd_wipe(void) {
    term_scroll_count = 0;
    term_scroll_head = 0;
    term_scroll_off = 0;
}

/* ============================================================
 * os-inst -- install MiniWin onto another disk / partition.
 *   os-inst ?        explain it
 *   os-inst list     the IDE disks and their partitions, with the id to use
 *   os-inst <id>     vet the target, show what would be erased, ask for YES, then install (src/drivers/storage/os_inst.h)
 * The install runs as a background job (term_install_poll(), called every frame), so the screen keeps
 * updating and the progress line moves; the scrollback is 40 columns wide, so every message is short.
 * ============================================================ */
static int term_inst_owner = 0;           /* the MiniShell that started the running install: its progress lines go there */

/* word-wraps `text` into rows of at most term_wrap_cols() (the window's current width, never under 40), each indented by `indent` spaces */
void term_print_wrapped(const char *text, int indent) {
    char row[TERM_COLS + 1];
    u32 i = 0;
    while (text[i]) {
        u32 l = 0;
        for (int k = 0; k < indent; k++) row[l++] = ' ';
        u32 limit = (u32)term_wrap_cols() - (u32)indent, take = 0, last_space = 0;
        while (text[i + take] && take < limit) { if (text[i + take] == ' ') last_space = take; take++; }
        if (text[i + take] && last_space > 0) take = last_space;       /* break at the last space that fits */
        for (u32 k = 0; k < take; k++) row[l++] = text[i + k];
        row[l] = 0;
        term_print(row);
        i += take;
        while (text[i] == ' ') i++;
    }
}

/* "64 MB" / "2.5 GB" */
void term_fmt_size(char *out, u32 *len, u32 cap, u32 sectors) {
    u32 mb = sectors / 2048;
    if (mb >= 10240) {
        append_uint(out, len, cap, mb / 1024);
        append_str(out, len, cap, ".");
        append_uint(out, len, cap, (mb % 1024) * 10 / 1024);
        append_str(out, len, cap, " GB");
    } else {
        append_uint(out, len, cap, mb);
        append_str(out, len, cap, " MB");
    }
}

static void term_inst_help(void) {
    term_print("os-inst - install MiniWin on a disk");
    term_print("  os-inst ?       this help");
    term_print("  os-inst list    disks and their ids");
    term_print("  os-inst <id> <arch>");
    term_print("                  install onto <id>");
    term_print("arch = i386 (32-bit; x86_64 later)");
    term_print("id = <type><disk><part>");
    term_print("  type  ide sata nvme scsi usb");
    term_print("  disk  1, 2, 3 ... (which disk)");
    term_print("  part  2 digits: 01 02 03 ...");
    term_print("        00 = the whole disk");
    term_print("  sata103 = sata disk 1, part 3");
    term_print("  ide200  = whole ide disk 2");
    term_print("this build drives ide sata scsi nvme:");
    term_print("  ide1..4 = primary/secondary");
    term_print("            master/slave");
    term_print("  sata1.. = AHCI disks, in order");
    term_print("  scsi1.. = LSI Logic (MPT) disks");
    term_print("  nvme1.. = NVMe SSDs (namespace 1)");
    term_print("It copies the system, not your");
    term_print("files, and asks before writing.");
    term_print("Never the disk it is running from.");
}

static void term_inst_list(void) {
    if (!st_scanned) st_scan();
    char line[TERM_COLS + 1]; u32 l;
    int any = 0;
    for (int d = 0; d < BLK_DEV_MAX; d++) {
        int type = blk_type_of(d);
        u32 num = (u32)(d - blk_first_of(type)) + 1;
        if (!st_devs[d].present && type != ST_IDE) continue;     /* ide positions are always listed; sata disks only when found */
        char id[16]; l = 0;
        st_format_id((st_type_t)type, num, 0, id);
        { int n = 0; while (id[n]) n++; id[n - 2] = 0; }          /* "ide1" / "sata1" -- the disk, without the 2 partition digits */
        append_str(line, &l, sizeof(line), id);
        if (!st_devs[d].present) { append_str(line, &l, sizeof(line), "  (nothing)"); term_print(line); continue; }
        any = 1;
        append_str(line, &l, sizeof(line), "  ");
        term_fmt_size(line, &l, sizeof(line), st_devs[d].sectors);
        append_str(line, &l, sizeof(line), "  ");
        append_str(line, &l, sizeof(line), st_devs[d].model);
        term_print(line);
        if (d == blk_boot_dev) term_print("  <- MiniWin is running from here");
        st_part_t parts[16];
        int n = st_list_partitions(d, parts, 16);
        for (int i = 0; i < n; i++) {
            l = 0;
            st_format_id((st_type_t)type, num, (u32)parts[i].number, id);
            append_str(line, &l, sizeof(line), "  ");
            append_str(line, &l, sizeof(line), id);
            append_str(line, &l, sizeof(line), "  ");
            term_fmt_size(line, &l, sizeof(line), parts[i].sectors);
            if (parts[i].is_gpt) append_str(line, &l, sizeof(line), "  gpt");
            else if (parts[i].extended_container) append_str(line, &l, sizeof(line), "  extended");
            else {
                static const char hx[] = "0123456789ABCDEF";
                append_str(line, &l, sizeof(line), "  type ");
                char t[3] = { hx[parts[i].type >> 4], hx[parts[i].type & 15], 0 };
                append_str(line, &l, sizeof(line), t);
            }
            if (d == blk_boot_dev && st_overlap(parts[i].start, parts[i].sectors, blk_boot_base, ST_INSTALL_SECTORS))
                append_str(line, &l, sizeof(line), " (running)");
            term_print(line);
        }
        if (n == 0) term_print("  no partition table");
        l = 0;
        st_format_id((st_type_t)type, num, 0, id);
        append_str(line, &l, sizeof(line), "  whole disk: ");
        append_str(line, &l, sizeof(line), id);
        term_print(line);
    }
    if (!any) term_print("  no ide/sata/scsi/nvme/usb disk found");
    term_print("usb: drives on xHCI show as usb1, usb2, ... (lsusb lists the devices)");
}

static void term_inst_start(void) {
    inst_begin(&term_inst_target, st_boot_id);
    term_inst_owner = term_sel;
    term_inst_last_pct = 0xFFFFFFFFu;
    term_inst_progress_head = -1;
    term_print("  installing... do not power off");
}

/* os-inst <id> */
static void term_cmd_osinst(const char *arg, const char *arch) {
    if (arg[0] == 0 || term_streq(arg, "?")) { term_inst_help(); return; }
    if (term_streq(arg, "list")) { term_inst_list(); return; }
    if (arch[0]) {
        int a = inst_arch_check(arch);
        if (a < 0) { char l2[TERM_COLS + 1]; u32 k = 0; append_str(l2, &k, sizeof(l2), "  unknown architecture: "); append_str(l2, &k, sizeof(l2), arch); term_print(l2); term_print_wrapped("arch: i386  (x86_64: not available yet)", 2); return; }
        if (a == 0) { char l2[TERM_COLS + 1]; u32 k = 0; append_str(l2, &k, sizeof(l2), "  cannot install for "); append_str(l2, &k, sizeof(l2), arch); term_print(l2); term_print_wrapped("MiniWin is a 32-bit (i386) system; there is no 64-bit kernel yet, so only i386 installs can be made.", 2); return; }
    }
    st_target_t t;
    int r = st_resolve(arg, &t);
    if (r != ST_OK) { term_print_wrapped(st_error_text(r), 2); return; }

    inst_probe_t pr;
    inst_probe(&t, &pr);
    char line[TERM_COLS + 1]; u32 l = 0;
    append_str(line, &l, sizeof(line), "target: ");
    append_str(line, &l, sizeof(line), t.id);
    append_str(line, &l, sizeof(line), t.whole ? "  (whole disk)" : "  (partition)");
    term_print(line);
    l = 0;
    append_str(line, &l, sizeof(line), "  ");
    append_str(line, &l, sizeof(line), st_devs[t.pos].model);
    append_str(line, &l, sizeof(line), ", ");
    term_fmt_size(line, &l, sizeof(line), t.sectors);
    term_print(line);
    l = 0;
    append_str(line, &l, sizeof(line), "  starts at sector ");
    append_uint(line, &l, sizeof(line), t.base);
    term_print(line);
    if (!pr.readable)          term_print("  warning: cannot read it first");
    else if (pr.miniwin)       term_print("  it already holds a MiniWin");
    else if (pr.non_empty)     term_print("  it holds data (not empty)");
    else                       term_print("  it looks empty");
    if (t.whole && pr.partitions > 0) {
        l = 0;
        append_str(line, &l, sizeof(line), "  destroys the partition table (");
        append_uint(line, &l, sizeof(line), (u32)pr.partitions);
        append_str(line, &l, sizeof(line), ")");
        term_print(line);
    }
    term_print("It writes MiniWin + a new empty");
    term_print("filesystem there and erases it.");
    term_print("Type YES to install; else cancels.");
    term_inst_target = t;
    term_inst_pending = 1;
}

/* Called every frame from the main loop: advances a running install and keeps the progress line current. */
static void term_install_poll_in_owner(void);
void term_install_poll(void) {
    if (!inst_active() || inst_gui_owns) return;          /* (the INSTALL window of the live disc steps its own job) */
    int keep = term_sel; term_sel = term_inst_owner;      /* the progress line is the owner's */
    term_install_poll_in_owner();
    term_sel = keep;
}

static void term_install_poll_in_owner(void) {
    int phase = inst_step(24);
    if (phase == INST_PHASE_WRITE || phase == INST_PHASE_VERIFY) {
        u32 pct = inst_percent() / 5 * 5;                         /* update in 5% steps */
        if (pct != term_inst_last_pct) {
            term_inst_last_pct = pct;
            char line[TERM_COLS + 1]; u32 l = 0;
            append_str(line, &l, sizeof(line), phase == INST_PHASE_WRITE ? "  writing  " : "  checking ");
            append_uint(line, &l, sizeof(line), inst_percent());
            append_str(line, &l, sizeof(line), "%");
            int last = (term_scroll_head + TERM_SCROLLBACK_ROWS - 1) % TERM_SCROLLBACK_ROWS;
            if (term_inst_progress_head == last) {                // the progress line is still the newest row: rewrite it
                u32 i = 0; while (line[i] && i < TERM_COLS) { term_scrollback[last][i] = line[i]; i++; } term_scrollback[last][i] = 0;
            } else {
                term_print(line);
                term_inst_progress_head = (term_scroll_head + TERM_SCROLLBACK_ROWS - 1) % TERM_SCROLLBACK_ROWS;
            }
        }
    } else if (phase == INST_PHASE_DONE) {
        { int last = (term_scroll_head + TERM_SCROLLBACK_ROWS - 1) % TERM_SCROLLBACK_ROWS;
          if (term_inst_progress_head == last) { const char *f = "  checking 100%"; u32 i = 0; while (f[i]) { term_scrollback[last][i] = f[i]; i++; } term_scrollback[last][i] = 0; } }
        term_print("  done: written and verified");
        term_print_wrapped(inst_mbr_text(inst.mbr_result), 2);
        char line[TERM_COLS + 1]; u32 l = 0;
        append_str(line, &l, sizeof(line), "  installed on ");
        append_str(line, &l, sizeof(line), inst.t.id);
        term_print(line);
        term_print("  boot that disk to use it");
    } else if (phase == INST_PHASE_FAILED) {
        char line[TERM_COLS + 1]; u32 l = 0;
        term_print("  INSTALL FAILED");
        term_print_wrapped(inst_error_text(inst.err), 2);
        append_str(line, &l, sizeof(line), "  at sector ");
        append_uint(line, &l, sizeof(line), inst.err_lba);
        term_print(line);
        term_print("  the target is not bootable now");
    }
}

/* Runs whatever's currently in term_input_buf, echoing the command
 * itself into the scrollback first (so the transcript reads like a
 * real session -- prompt, command, output -- rather than just output
 * with no record of what triggered it), then clears the input line. */
static void term_run_input_inner(void);

/* The commands of a root session may change the system directories (vfs_priv), those of a user session may not; programs started from here run
 * later, as users. */
/* A MiniShell command given from outside (a shortcut on the desktop): a new shell runs it. 0, or why there is none. */
const char *term_run_command(const char *line) {
    const char *why = term_open_new();
    u32 i = 0;
    for (; line[i] && i + 1 < sizeof term_input_buf; i++) term_input_buf[i] = line[i];
    term_input_buf[i] = 0; term_input_len = (int)i;
    term_run_input();
    term_input_buf[0] = 0; term_input_len = 0;
    return why;
}

void term_run_input(void) {
    int me = term_sel;
    term_str_copy(vfs_cwd, term_cwd, sizeof vfs_cwd);                  /* vfs_cwd is the file system's one current directory: this shell's is loaded for the command ... */
    vfs_priv = term_is_root; term_run_input_inner(); vfs_priv = 0;
    term_sel = me;
    term_str_copy(term_cwd, vfs_cwd, sizeof term_cwd);                 /* ... and the (maybe new) one is kept for the next */
}

static void term_run_input_inner(void) {
    char echoed[TERM_COLS + 1]; u32 el = 0;
    if (term_pw_mode != TP_NONE) { term_pw_submit(); return; }          /* a password is being typed: not a command, and never echoed */
    char prompt[PROMPT_MAX]; int pn1, pn2;
    term_prompt_parts(prompt, sizeof prompt, &pn1, &pn2);
    append_str(echoed, &el, sizeof(echoed), prompt);
    append_str(echoed, &el, sizeof(echoed), term_input_buf);
    term_print_prompt(echoed, pn1, pn2);

    /* An install is waiting for its YES, or is running: those two states own the keyboard. */
    if (term_inst_pending) {
        term_inst_pending = 0;
        if (term_streq(term_input_buf, "YES")) term_inst_start();
        else term_print("  cancelled, nothing was written");
        term_input_buf[0] = 0;
        term_input_len = 0;
        return;
    }
    if (inst_active()) {
        term_print("  install running, please wait");
        term_input_buf[0] = 0;
        term_input_len = 0;
        return;
    }

    if (part_pending.active && part_pending.owner == term_sel) {   /* a format/delete/merge is waiting for its YES (typed in the shell that asked) */
        if (term_streq(term_input_buf, "YES")) part_exec_pending();
        else { part_pending.active = 0; term_print("  cancelled, nothing was changed"); }
        term_input_buf[0] = 0;
        term_input_len = 0;
        return;
    }
    char tokens[5][TERM_INPUT_MAXLEN + 1];
    int n = term_tokenize(term_input_buf, tokens);

    if (n == 0) {
        /* blank line -- print nothing, same as a real shell */
    } else if (term_streq(tokens[0], "?")) {
        term_cmd_help();
    } else if (term_streq(tokens[0], "peek")) {
        term_cmd_peek();
    } else if (term_streq(tokens[0], "rd")) {
        term_cmd_read(n > 1 ? tokens[1] : "");
    } else if (term_streq(tokens[0], "del")) {
        term_cmd_del(n > 1 ? tokens[1] : "");
    } else if (term_streq(tokens[0], "apps")) {
        term_cmd_apps();
    } else if (term_streq(tokens[0], "ps")) {
        term_cmd_ps();
    } else if (term_streq(tokens[0], "mwpm")) {
        term_cmd_mwpm(n > 1 ? tokens[1] : "", n > 2 ? tokens[2] : "");
    } else if (term_streq(tokens[0], "kill")) {
        term_cmd_kill(n > 1 ? tokens[1] : "");
    } else if (term_streq(tokens[0], "run")) {
        term_cmd_run(n > 1 ? tokens[1] : "", n > 2 ? tokens[2] : "", n > 3 ? tokens[3] : "", n > 4 ? tokens[4] : "");
    } else if (term_streq(tokens[0], "part")) {
        term_cmd_part(n > 1 ? tokens[1] : "", n > 2 ? tokens[2] : "", n > 3 ? tokens[3] : "", n > 4 ? tokens[4] : "");
    } else if (term_cmd_is(tokens[0], "lsusb plug")) {
        term_cmd_usb();
    } else if (term_cmd_is(tokens[0], "pwd where")) {
        term_cmd_where();
    } else if (term_cmd_is(tokens[0], "cd go")) {
        term_cmd_go(n > 1 ? tokens[1] : "");
    } else if (term_cmd_is(tokens[0], "ls dir look")) {
        term_cmd_look(n > 1 ? tokens[1] : "");
    } else if (term_cmd_is(tokens[0], "mkdir md dig")) {
        term_cmd_dig(n > 1 ? tokens[1] : "");
    } else if (term_cmd_is(tokens[0], "rm")) {
        term_cmd_zap(n > 1 ? tokens[1] : "");
    } else if (term_cmd_is(tokens[0], "cat type")) {
        term_cmd_cat(n > 1 ? tokens[1] : "");
    } else if (term_cmd_is(tokens[0], "touch new")) {
        term_cmd_new(n > 1 ? tokens[1] : "");
    } else if (term_cmd_is(tokens[0], "cp copy dup")) {
        term_cmd_dup(n > 1 ? tokens[1] : "", n > 2 ? tokens[2] : "");
    } else if (term_cmd_is(tokens[0], "mv move")) {
        term_cmd_ship(n > 1 ? tokens[1] : "", n > 2 ? tokens[2] : "");
    } else if (term_streq(tokens[0], "root")) {
        if (term_is_root) term_print("  you are root already");
        else { term_pw_mode = term_pw_is_set() ? TP_LOGIN : TP_NEW; if (term_pw_mode == TP_NEW) term_print("  there is no root password yet: choose one"); }
    } else if (term_streq(tokens[0], "whoami")) {
        { char w[64]; u32 m = 0; w[0] = 0; append_str(w, &m, sizeof w, "  "); append_str(w, &m, sizeof w, term_is_root ? "root" : sys_user); term_print(w); }
    } else if (term_streq(tokens[0], "user")) {
        if (!term_is_root) term_print("  you are a user already");
        else { term_is_root = 0; term_print("  you are a user now"); }
    } else if (term_streq(tokens[0], "tick")) {
        term_cmd_tick();
    } else if (term_streq(tokens[0], "fetch")) {
        term_cmd_fetch();
    } else if (term_streq(tokens[0], "mem")) {
        term_cmd_mem(n > 1 ? tokens[1] : "");
    } else if (term_streq(tokens[0], "os-inst")) {
        term_cmd_osinst(n > 1 ? tokens[1] : "", n > 2 ? tokens[2] : "");
    } else if (term_cmd_is(tokens[0], "clear cls wipe")) {
        term_cmd_wipe();
    } else if (term_cmd_is(tokens[0], "reboot re")) {
        system_restart();
    } else if (term_cmd_is(tokens[0], "shutdown poweroff off")) {
        system_shutdown();
    } else {
        char line[TERM_COLS + 1]; u32 l = 0;
        append_str(line, &l, sizeof(line), "  unknown command: ");
        append_str(line, &l, sizeof(line), tokens[0]);
        term_print(line);
        term_print("  type ? for a list of commands");
    }

    term_input_buf[0] = 0;
    term_input_len = 0;
}

int term_close_hit(int px, int py) { return in_rect(px, py, term_btn_close_x(), term_btn_y(), BTN_W, BTN_H); }

int term_min_hit(int px, int py)   { return in_rect(px, py, term_btn_min_x(),   term_btn_y(), BTN_W, BTN_H); }

int term_max_hit(int px, int py)   { return in_rect(px, py, term_btn_max_x(),   term_btn_y(), BTN_W, BTN_H); }

int term_titlebar_drag_hit(int px, int py) {
    if (!in_rect(px, py, term_win.x + 1, term_win.y + 1, term_win.w - 2, TITLEBAR_H)) return 0;
    if (in_rect(px, py, term_btn_min_x(), term_btn_y(), BTN_W, BTN_H)) return 0;
    if (in_rect(px, py, term_btn_max_x(), term_btn_y(), BTN_W, BTN_H)) return 0;
    if (in_rect(px, py, term_btn_close_x(), term_btn_y(), BTN_W, BTN_H)) return 0;
    return 1;
}

/* One scrollback row, kerned (1.1-alpha-14). The row is still a grid of columns (that is what the wrapping, the horizontal scroll and every
 * table the shell prints work in), so only the letters INSIDE a phrase are tucked together: a phrase starts on its own column and runs to the
 * next gap of two or more spaces (or the end), so indentation and column-aligned output (help, ls, hexdump) keep lining up while ordinary
 * sentences read proportionally. A kerned phrase is never wider than the cells it occupied, so it cannot run into the next column.
 * Hangul (typed through the IME, echoed back) is drawn too: three bytes, one column. `s` is modified temporarily (and put back). Kerning off:
 * every letter is a full cell, as before. */
static void term_draw_row(int x, int y, char *s, u32 color) {
    u32 i = 0; int dcol = 0;                                  /* i = byte, dcol = display column (a Hangul syllable is 3 bytes but ONE column) */
    while (s[i]) {
        if (s[i] == ' ') { i++; dcol++; continue; }
        u32 st = i; int sc = dcol;
        while (s[i] && !(s[i] == ' ' && (s[i + 1] == ' ' || !s[i + 1]))) {
            i += (ko_utf8_char_len((unsigned char)s[i]) == 3 && s[i + 1] && s[i + 2]) ? 3 : 1;
            dcol++;
        }
        char sv = s[i]; s[i] = 0;
        font_draw_k(x + sc * FONT_CELL, y, s + st, color);     /* UTF-8 aware, kerned (or on the plain grid with Kerning off) */
        s[i] = sv;
    }
}

/* The window's whole text (oldest line first, one per line) onto the Clipboard; if it is longer than CLIP_MAX the newest lines that fit. 0 = nothing to copy. */
int term_copy_all(void) {
    static char buf[CLIP_MAX + 1];
    if (!term_sb || term_scroll_count <= 0) return 0;
    int n = term_scroll_count, start = (term_scroll_head - n + TERM_SCROLLBACK_ROWS) % TERM_SCROLLBACK_ROWS, first = n;
    u32 total = 0;
    while (first > 0) {                                                   /* from the newest line backwards while they fit */
        const char *r = term_sb[(start + first - 1) % TERM_SCROLLBACK_ROWS]; u32 l = 0; while (r[l]) l++;
        if (total + l + 1 > CLIP_MAX) break;
        total += l + 1; first--;
    }
    u32 len = 0;
    for (int k = first; k < n; k++) {
        const char *r = term_sb[(start + k) % TERM_SCROLLBACK_ROWS];
        for (u32 i = 0; r[i]; i++) buf[len++] = r[i];
        buf[len++] = '\n';
    }
    if (len) len--;                                                       /* no newline after the last line */
    return len ? clip_set(buf, len) : 0;
}

/* Empties the window (the command line stays). */
void term_clear_output(void) { term_scroll_count = 0; term_scroll_head = 0; term_scroll_off = 0; term_hscroll = 0; }

int term_input_hit(int px, int py) {
    return in_rect(px, py, term_input_x(), term_input_y(), term_input_w(), TERM_INPUT_H);
}

int term_vis_cols(void) { int c = (term_win.w - 8 - SB_W) / FONT_CELL; return c < 1 ? 1 : c; }

int term_wrap_cols(void) { int c = term_vis_cols(); return c < TERM_COLS_MIN ? TERM_COLS_MIN : (c > TERM_COLS ? TERM_COLS : c); }

int term_visible_rows(void) { int n = (term_output_h() - 2) / FONT_LINE_H; return n < 1 ? 1 : n; }

const mb_menu_t term_menus[TERM_MENU_N] = {
    { { "Shell", "\xec\x85\xb8" }, 3, { { "Clear screen", "\xed\x99\x94\xeb\xa9\xb4 \xec\xa7\x80\xec\x9a\xb0\xea\xb8\xb0" }, { "Command list", "\xeb\xaa\x85\xeb\xa0\xb9 \xeb\xaa\xa9\xeb\xa1\x9d" }, { "Close window", "\xec\xb0\xbd \xeb\x8b\xab\xea\xb8\xb0" } } },
    { { "View",  "\xeb\xb3\xb4\xea\xb8\xb0" }, 3, { { "Scroll up", "\xec\x9c\x84\xeb\xa1\x9c \xec\x8a\xa4\xed\x81\xac\xeb\xa1\xa4" }, { "Scroll down", "\xec\x95\x84\xeb\x9e\x98\xeb\xa1\x9c \xec\x8a\xa4\xed\x81\xac\xeb\xa1\xa4" }, { "Jump to newest", "\xeb\xa7\xa8 \xec\x95\x84\xeb\x9e\x98\xeb\xa1\x9c" } } },
    { { "Tools", "\xeb\x8f\x84\xea\xb5\xac" }, 4, { { "Disks (part list)", "\xeb\x94\x94\xec\x8a\xa4\xed\x81\xac (part list)" }, { "Look here", "\xec\x97\xac\xea\xb8\xb0 \xeb\x91\x98\xeb\x9f\xac\xeb\xb3\xb4\xea\xb8\xb0" }, { "USB devices", "USB \xec\x9e\xa5\xec\xb9\x98" }, { "Time and date", "\xec\x8b\x9c\xea\xb0\x84\xea\xb3\xbc \xeb\x82\xa0\xec\xa7\x9c" } } },
    { { "Help",  "\xeb\x8f\x84\xec\x9b\x80\xeb\xa7\x90" }, 2, { { "About MiniShell", "MiniShell \xec\xa0\x95\xeb\xb3\xb4" }, { "Command list", "\xeb\xaa\x85\xeb\xa0\xb9 \xeb\xaa\xa9\xeb\xa1\x9d" } } },
};

static void term_menu_run(const char *cmd) {          /* an item that is just a command: type it for the user, exactly as if they had */
    if (term_pw_mode != TP_NONE) return;                  /* the input line belongs to a password prompt right now */
    u32 i = 0;
    while (cmd[i] && i < TERM_INPUT_MAXLEN) { term_input_buf[i] = cmd[i]; i++; }
    term_input_buf[i] = 0;
    term_input_len = i;
    tf_to_end(&term_input_tf, term_input_buf);
    term_run_input();
}

void term_menu_action(int menu, int item) {
    if (menu == 0) {
        if (item == 0) term_cmd_wipe();
        else if (item == 1) term_cmd_help();
        else { term_win.open = 0; term_session_end(); win_z_remove(term_id()); }
    } else if (menu == 1) {
        if (item == 0) term_scroll_by(term_visible_rows() - 2);
        else if (item == 1) term_scroll_by(-(term_visible_rows() - 2));
        else term_scroll_off = 0;
    } else if (menu == 2) {
        static const char *const cmds[4] = { "part list", "ls", "lsusb", "tick" };
        if (item >= 0 && item < 4) term_menu_run(cmds[item]);
    } else {
        if (item == 0) {
            term_print("MiniShell - the MiniWin shell");
            term_print("  " MW_VERSION ", " MW_SLOGAN);
            term_print("  codename " MW_CODENAME);
            term_print("  ? lists every command");
        } else term_cmd_help();
    }
}

/* A row that begins with an echoed prompt: its pieces in their colours -- [0, n1) "user@pc" green, the ':' white, then n2 bytes of directory blue, the '$' or '#' white, and
 * the rest (a space, the command) as every row. `shown` is the part of the row that is in view and `off` the byte it starts at in the row; each piece sits at its own column. */
static void term_draw_spans(int x, int y, char *shown, int off, int n1, int n2) {
    int end[4] = { n1, n1 + 1, n1 + 1 + n2, n1 + 2 + n2 };
    u32 col[5] = { TERM_C_USER, TERM_C_PUNCT, TERM_C_DIR, TERM_C_PUNCT, TH_CONSOLE_TEXT };
    /* The row is drawn word by word on the column grid, exactly as term_draw_row() does (a word is kerned inside, words start on a cell), so that
     * the colours change nothing about where the text sits. A word that holds more than one colour (user@pc:/dir#) is drawn in pieces: each piece
     * starts where the kerned width of the pieces before it ends. */
    u32 i = 0; int dcol = 0;
    while (shown[i]) {
        if (shown[i] == ' ') { i++; dcol++; continue; }
        u32 st = i; int sc = dcol;
        while (shown[i] && !(shown[i] == ' ' && (shown[i + 1] == ' ' || !shown[i + 1]))) {
            i += (ko_utf8_char_len((unsigned char)shown[i]) == 3 && shown[i + 1] && shown[i + 2]) ? 3 : 1;
            dcol++;
        }
        char sv = shown[i]; shown[i] = 0;
        u32 a = st;
        while (a < i) {
            int ci = 0; while (ci < 4 && (int)a + off >= end[ci]) ci++;           /* which colour the byte at a has */
            u32 z = i;
            if (ci < 4 && (u32)(end[ci] - off) < z) z = (u32)(end[ci] - off);       /* the piece ends where the colour changes */
            char sp = shown[z]; shown[z] = 0;
            int px = x + sc * FONT_CELL;
            if (a > st) { char sq = shown[a]; shown[a] = 0; px += font_width_k(shown + st); shown[a] = sq; }
            font_draw_k(px, y, shown + a, col[ci]);
            shown[z] = sp;
            a = z;
        }
        shown[i] = sv;
    }
}

void draw_terminal_window(void) {
    int wx = term_win.x, wy = term_win.y, ww = term_win.w, wh = term_win.h;

    ui_window_frame_ic(wx, wy, ww, wh, term_win.maximized, "MINISHELL.mwp", IC_TERM);
    ui_titlebar_buttons(term_btn_min_x(), term_btn_max_x(), term_btn_close_x(), term_btn_y(),
                        pressed_btn_kind == BTN_MIN && pressed_btn_win == term_id(),
                        pressed_btn_kind == BTN_MAX && pressed_btn_win == term_id(),
                        pressed_btn_kind == BTN_CLOSE && pressed_btn_win == term_id());

    mb_draw_bar(term_id(), wx, wy, ww, term_menus, TERM_MENU_N);

    /* Scrollback: black background (classic terminal look, and a clean
     * visual break from every other window's light-gray body), showing
     * as many of the most recent lines as the window is tall and as many
     * columns of them as it is wide (scrolled sideways by term_hscroll). */
    term_sb_ensure();
    if (!term_session_on) term_session_begin();                       /* the first frame after the window was opened */
    term_prefill_give();
    int oy = term_output_y();
    int oh = term_output_h();
    int rows = term_visible_rows(), cols = term_vis_cols();
    { int mx = term_max_len() - cols; if (mx < 0) mx = 0; if (term_hscroll > mx) term_hscroll = mx; }     /* the window grew: no empty space past the text */
    { int mo = term_scroll_count - rows; if (mo < 0) mo = 0; if (term_scroll_off > mo) term_scroll_off = mo; }
    bb_fillrect(wx + 2, oy, ww - 4, oh, TH_CONSOLE);

    sb_draw(term_id());
    if (term_hbar_shown()) {
        bb_fillrect(wx + ww - 3 - SB_W, term_hbar_y(), SB_W, SB_W, TH_FACE);      /* the corner where the two bars meet */
        sb_draw_h(term_id());
    }
    int visible = term_scroll_count < rows ? term_scroll_count : rows;
    int start = (term_scroll_head - term_scroll_off - visible + 2 * TERM_SCROLLBACK_ROWS) % TERM_SCROLLBACK_ROWS;
    for (int i = 0; i < visible && term_sb; i++) {
        int ridx = (start + i) % TERM_SCROLLBACK_ROWS;
        const char *row = term_scrollback[ridx];
        int len = 0; while (row[len]) len++;
        if (len <= term_hscroll) continue;                       /* this line ends before the visible columns begin */
        char shown[TERM_COLS + 1]; int k = 0;
        int c0 = term_hscroll; while (c0 < len && ((unsigned char)row[c0] & 0xC0) == 0x80) c0++;      /* never start inside a Hangul syllable */
        for (int c = c0; c < len && k < cols; c++) shown[k++] = row[c];
        while (k > 0 && ((unsigned char)shown[k - 1] & 0xC0) == 0x80) k--;                              /* ... or end inside one */
        if (k > 0 && ((unsigned char)shown[k - 1] & 0xC0) == 0xC0) k--;
        shown[k] = 0;
        if (term_sb_pa && term_sb_pa[2 * ridx]) term_draw_spans(wx + 4, oy + 2 + i * FONT_LINE_H, shown, c0, term_sb_pa[2 * ridx], term_sb_pa[2 * ridx + 1]);     /* an echoed prompt: in colours */
        else term_draw_row(wx + 4, oy + 2 + i * FONT_LINE_H, shown, TH_CONSOLE_TEXT);     /* kerned phrases on the column grid */
    }

    /* Input row: sunken field, "> " prompt drawn as part of the same
     * string. When prompt + input is wider than the field, the line is
     * drawn from its END (the caret stays visible, the beginning slides
     * off the left edge) instead of running past the window frame. */
    int ix = term_input_x(), iy = term_input_y(), iw = term_input_w();
    ui_field(ix, iy, iw, TERM_INPUT_H, TH_CONSOLE, term_input_focused);

    char prompt[PROMPT_MAX]; int pn1, pn2;
    term_prompt_parts(prompt, sizeof prompt, &pn1, &pn2);
    /* the prompt (user@pc green, ':' white, the directory blue, '$' white), then the line: kerned, with a caret you can move and a selection (a password is shown as stars);
     * when it is wider than the field it scrolls so the caret stays in view -- ui/textfield.h */
    tf_spans_t sp = { 0, { 0 }, { 0 } };
    if (pn1 > 0) { sp.n = 4; sp.bytes[0] = pn1; sp.bytes[1] = 1; sp.bytes[2] = pn2; sp.bytes[3] = 1; sp.color[0] = TERM_C_USER; sp.color[1] = TERM_C_PUNCT; sp.color[2] = TERM_C_DIR; sp.color[3] = TERM_C_PUNCT; }
    tf_draw_spans(&term_input_tf, term_input_buf, term_input_flags(), ix + 3, iy + 3, iw - 6, prompt, term_input_focused, TH_CONSOLE_TEXT, &sp);
    mb_draw_drop(term_id(), wx, wy, term_menus, TERM_MENU_N);
}

