/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_TERMINAL_H
#define MW_APPS_TERMINAL_H
#include "apps/shell_prompt.h"
#include "drivers/storage/storage.h"
#include "fs/vfs/vfs.h"
#include "gfx/font/font.h"
#include "kernel/types.h"
#include "lib/string/util.h"
#include "ui/menubar.h"
#include "ui/scrollbar.h"
#include "ui/textfield.h"
#include "ui/theme.h"
#include "ui/window.h"

/* apps/terminal.h -- MINISHELL.MWP: the command-line app and its commands.
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* Forward declarations -- term_run_input() (below) needs to call all
 * three of these for its `re`/`off`/`run` commands, but each is only
 * actually *defined* much further down this file (render_frame() is the
 * main-loop's own redraw entry point; system_restart()/system_shutdown()
 * are SETTING.MWP's power-menu actions, reused here so Terminal's `re`
 * and `off` behave identically instead of duplicating the triple-fault/
 * cli+hlt tricks). Declaring them here instead of moving Terminal's
 * whole section after them keeps this newer app grouped with the rest
 * of the top-level windows (Notepad/Setting/Web/Terminal, in that
 * order) rather than tacked onto the end of the file. */
void render_frame(int mouse_x, int mouse_y, const char *status_msg);
void system_restart(void);
void system_shutdown(void);

/* ============================================================
 * MiniShell.mwp -- MiniWin's command-line app. Built into the kernel
 * today for the same historical reason NOTEPAD/SETTING/WEB are (they
 * all predate src/kernel/syscall/mwp.h's loadable-program format) -- see this
 * file's "Project name: MWP" note in README.md. Its actual job,
 * though, is to be the thing that DOES use the loadable-program format:
 * its `run` command is the only place in this OS a person can load and
 * execute an arbitrary .mwp from a program slot (see src/kernel/syscall/mwp.h);
 * every other app is fixed at boot.
 *
 * Commands are deliberately NOT named after their Unix or DOS
 * equivalents (no ls, rm, cat, dir, del, type, ...) -- short original
 * words picked for what they plainly mean, so this reads as MiniWin's
 * own command line rather than a scaled-down clone of somebody else's:
 *   ?     - list every command below, with a one-line description
 *   peek  - list the four document slots (src/fs/mwfs/fs.h's FS_MAX_FILES)
 *   rd    - print one document's contents to the scrollback
 *   del   - delete one document
 *   apps  - list the four program slots (src/kernel/syscall/mwp.h's programs)
 *   run   - load and execute a program by name (src/kernel/syscall/mwp.h's mwp_run())
 *   tick  - print the current time and date (src/drivers/timer/rtc.h)
 *   fetch - print OS name/version, screen mode, and disk-slot usage
 *   os-inst - install MiniWin on another disk or partition (src/drivers/storage/os_inst.h); `os-inst ?` explains it
 *   wipe  - clear the scrollback
 *   re    - restart the machine (same triple-fault trick SETTING.MWP's
 *           power menu already uses)
 *   off   - halt the machine (same `cli; hlt` SETTING.MWP already uses)
 * ============================================================ */
/* THE SHELL'S GRID (1.1-alpha-12). Until alpha-11 the shell was a fixed 40 x 14 grid painted at the top-left of whatever window it
 * lived in: maximize it and a 40-column strip of text sat in a sea of black; shrink it and the same strip ran off the frame. Now
 * the grid follows the window:
 *   - TERM_COLS is the WIDEST line the scrollback can hold (128 columns; the largest screen MiniWin starts on is under 1300 px
 *     wide, which is 116 cells), and a line is stored at the width it was printed at;
 *   - how many rows and columns are SHOWN comes from the window's size (term_visible_rows / term_vis_cols), so a maximized shell
 *     uses all of its space and its prose (`help`, `cat`, wrapped messages) re-flows to the current width (term_wrap_cols);
 *   - when the window is narrower than the longest line, a HORIZONTAL scroll bar appears under the text (ui/scrollbar.h) and the
 *     view slides across the columns, so nothing is ever drawn past the frame.
 * The scrollback lives on the heap (mm.h) because 256 rows x 129 bytes is 33 KB and .bss has no such room to spare. */
#define TERM_COLS        128
#define TERM_COLS_MIN    40   /* the narrowest width prose is wrapped to (a smaller window scrolls sideways instead) */
#define TERM_SCROLLBACK_ROWS 256  /* ring buffer -- old lines just get
                                   * overwritten once this fills, no
                                   * "scrollback full" error to handle */
#define TERM_INPUT_MAXLEN 120

/* 1.1-alpha-15-q: MiniShell can be open TERM_MAX times. Everything one shell keeps is in a term_t; terms[term_sel] is the ACTIVE one (the window with the focus) and
 * the names below -- term_scroll_count, term_input_buf, term_is_root ... and term_win (ui/window.h) -- mean ITS fields, the way `pw` means a program window. A window that is
 * only looked at for a moment (drawing it, its scroll bar, the install's progress line) is selected with term_push() and given back with term_pop() (apps/notepad/windows.h),
 * so term_sel is always the one the user is working in. */
typedef struct {
    char (*sb)[TERM_COLS + 1];                          /* the scrollback ring (heap, allocated by the first line printed, given back when the window is closed) */
    u8   *sb_pa;                                        /* 2 bytes per row of it: when the row is an echoed prompt + command, how many bytes of "user@pc" and of the directory it starts with
                                                         * (so they are drawn in their colours); 0 for every other row */
    int  scroll_count;                                  /* how many rows have EVER been written (caps at TERM_SCROLLBACK_ROWS; used to know how far back there's real
                                                         * content vs. never-written rows) */
    int  scroll_head;                                   /* ring-buffer write cursor */
    int  scroll_off;                                    /* how many rows the view is scrolled back from the newest line (Up/Down keys); any new output snaps it back to 0 so
                                                         * fresh output is never hidden */
    int  hscroll;                                       /* how many columns the view is scrolled to the right (0 = the left edge) */
    char input_buf[TERM_INPUT_MAXLEN + 1];
    u32  input_len;
    int  input_focused;
    tf_t input_tf;                                      /* the command line's caret and selection (ui/textfield.h) */
    int  pw_mode;                                       /* TP_*: what the input line is asking for (below) */
    char pw_first[TERM_INPUT_MAXLEN + 1];               /* the first entry, while the confirmation is being typed */
    int  is_root;                                       /* the session's account */
    int  session_on;                                    /* 1 from the first frame after the window opens until it is closed */
    int  inst_pending;                                  /* an `os-inst` waits for the user to type YES */
    st_target_t inst_target;
    int  inst_progress_head;                            /* scrollback row holding the live "NN%" line, if it is still the last row */
    u32  inst_last_pct;
    char cwd[VFS_PATH_MAX];                             /* this shell's current directory (vfs_cwd is loaded from it for a command and stored back after it) */
} term_t;
extern term_t terms[TERM_MAX];
#define term_sb              (terms[term_sel].sb)
#define term_sb_pa           (terms[term_sel].sb_pa)
#define term_scrollback      term_sb
#define term_scroll_count    (terms[term_sel].scroll_count)
#define term_scroll_head     (terms[term_sel].scroll_head)
#define term_scroll_off      (terms[term_sel].scroll_off)
#define term_hscroll         (terms[term_sel].hscroll)
#define term_input_buf       (terms[term_sel].input_buf)
#define term_input_len       (terms[term_sel].input_len)
#define term_input_focused   (terms[term_sel].input_focused)
#define term_input_tf        (terms[term_sel].input_tf)
#define term_pw_mode         (terms[term_sel].pw_mode)
#define term_pw_first        (terms[term_sel].pw_first)
#define term_is_root         (terms[term_sel].is_root)
#define term_session_on      (terms[term_sel].session_on)
#define term_inst_pending    (terms[term_sel].inst_pending)
#define term_inst_target     (terms[term_sel].inst_target)
#define term_inst_progress_head (terms[term_sel].inst_progress_head)
#define term_inst_last_pct   (terms[term_sel].inst_last_pct)
#define term_cwd             (terms[term_sel].cwd)

/* The prompt's colours (1.1-alpha-15-r): user@pc green, ':' white, the directory blue, '$' or '#' white -- the same on every theme (the bright ones of the old VGA palette). */
#define TERM_C_USER   0x55FF55u
#define TERM_C_PUNCT  0xFFFFFFu
#define TERM_C_DIR    0x5555FFu
/* Like term_print(), for the echo of a command: the first n1 bytes are "user@pc", the next one ':', then n2 bytes of directory, then '$' or '#' -- they are drawn in colours. */
void term_print_prompt(const char *line, int n1, int n2);

/* Opens a MiniShell window of its own (the first closed one) and makes it the active one; returns the status line to show. All TERM_MAX open: says so, and the active one comes forward. */
const char *term_open_new(void);
const char *term_run_command(const char *line);
/* The MiniShell that gets text typed into it from outside (MiniFiles' "open in shell"): the active one if it is open, else the front-most open one, else a new one. */
void term_pick_for_shell(void);
/* Puts `cmd` + `arg` on the input line of the shell term_pick_for_shell() picked, without running it. A shell that is not there yet, or that is
 * asking for a password, gets it afterwards. */
void term_prefill(const char *cmd, const char *arg);
int  term_any_inst_pending(void);                       /* does ANY shell wait for the YES of an `os-inst`? */
void term_input_sync(void);

/* Appends one line to the scrollback ring buffer, truncating at
 * TERM_COLS if it's too long to fit a row rather than wrapping it --
 * simpler than word-wrap, and every message this file actually prints
 * was written short enough not to need it. */
void term_print(const char *s);

/* The longest line the scrollback holds (what the horizontal bar scrolls across). Scans only the rows that exist; lines are
 * short, so this is a few thousand byte reads -- nothing next to drawing one frame. */
int term_max_len(void);

/* Up/Down: move the view by `d` rows (positive = back in time), clamped to what exists. */
void term_scroll_by(int d);

int term_streq(const char *a, const char *b);

/* ============================================================ ACCOUNTS (1.1-alpha-13): root and user
 * The shell now has two accounts. They do not differ in what they may do yet -- that comes with the kernel work that follows (ring 3,
 * processes) -- but every session has one, the prompt shows it ("~#" is root, "~$" is a user) and the plumbing is in place:
 *   - The FIRST time MiniShell is opened on an image that has no root password, it asks for one (twice, to be sure, with the keys
 *     shown as *), stores it, and the session is root.
 *   - Closing the window ends the session. The next time MiniShell is opened it starts as a USER, and the command `root` asks for the
 *     password and makes it root; `user` goes back.
 * The password is kept in /etc/ROOT.PWD as 16 bytes of salt and a SHA-256 hash of salt + password, stretched over 1000 rounds, both in
 * hex (96 characters): the password itself is never written anywhere. Nothing here stops someone who can write the disk image from
 * deleting that file -- no password scheme can, without encrypting the volume. ============================================================ */
#define TERM_PW_FILE "/etc/ROOT.PWD"
enum { TP_NONE, TP_NEW, TP_CONFIRM, TP_LOGIN };           /* what the input line is asking for */
void term_pw_hex(char *o, const u8 *b, int n);
int term_pw_unhex(const char *s, u8 *b, int n);
void term_pw_hash(const u8 salt[16], const char *passwd, u8 out[32]);

void term_session_end(void);

/* rd <n> -- prints one document's raw contents into the scrollback, a
 * line at a time (splitting on the document's own '\n' bytes, same as
 * how Notepad's text buffer stores them). No line-wrap for a document
 * line longer than TERM_COLS -- term_print() already truncates, and a
 * saved .txt is exactly the kind of content that might genuinely be
 * wider than this window; `rd` is for a quick peek, not a full pager. */
void term_cmd_cat(const char *arg);                  /* shell_fs.h: shows a file by path */

/* del <n> -- deletes one document slot outright, no confirmation
 * dialog the way Notepad's own close-with-unsaved-changes flow has
 * one: Terminal is an expert tool by nature (typing an exact command
 * is already more deliberate than clicking an X), so this trusts
 * whoever typed it meant it. */
void term_cmd_zap(const char *arg);                    /* shell_fs.h: removes a file or an empty directory by path */

void term_cmd_ps(void);                 /* apps/progwin.h (it needs the program windows) */

/* ============================================================
 * os-inst -- install MiniWin onto another disk / partition.
 *   os-inst ?        explain it
 *   os-inst list     the IDE disks and their partitions, with the id to use
 *   os-inst <id>     vet the target, show what would be erased, ask for YES, then install (src/drivers/storage/os_inst.h)
 * The install runs as a background job (term_install_poll(), called every frame), so the screen keeps
 * updating and the progress line moves; the scrollback is 40 columns wide, so every message is short.
 * ============================================================ */
/* word-wraps `text` into rows of at most term_wrap_cols() (the window's current width, never under 40), each indented by `indent` spaces */
void term_print_wrapped(const char *text, int indent);

/* "64 MB" / "2.5 GB" */
void term_fmt_size(char *out, u32 *len, u32 cap, u32 sectors);

#include "apps/shell_fs.h"
#include "apps/shell_part.h"

/* Called every frame from the main loop: advances a running install and keeps the progress line current. */
void term_install_poll(void);

/* The commands of a root session may change the system directories (vfs_priv), those of a user session may not; programs started from here run
 * later, as users. */
void term_run_input(void);

static inline int term_btn_close_x(void) { return win_btn_close_x(&term_win, 2); }
static inline int term_btn_max_x(void)   { return win_btn_max_x(&term_win, 2); }
static inline int term_btn_min_x(void)   { return win_btn_min_x(&term_win, 2); }
static inline int term_btn_y(void)       { return win_btn_y(&term_win, 1); }

int term_close_hit(int px, int py);
int term_min_hit(int px, int py);
int term_max_hit(int px, int py);

int term_titlebar_drag_hit(int px, int py);

/* Input row sits at the bottom of the window (below the scrollback),
 * same "sunken text field" bevel language as MINIWEB.MWP's URL bar --
 * see that window's own comment for why sunken reads as "typeable." */
#define TERM_INPUT_H 18
static inline int term_input_y(void) { return term_win.y + term_win.h - TERM_INPUT_H - 3; }
static inline int term_input_x(void) { return term_win.x + 3; }
static inline int term_input_w(void) { return term_win.w - 6; }

/* The window's whole text (oldest line first, one per line) onto the Clipboard; if it is longer than CLIP_MAX the newest lines that fit. 0 = nothing to copy. */
int term_copy_all(void);
/* Empties the window (the command line stays). */
void term_clear_output(void);

static inline int term_input_flags(void) { return term_pw_mode != TP_NONE ? TF_PASS : TF_ASCII; }   /* a password prompt shows stars and cannot be copied */
int term_input_hit(int px, int py);

/* The text area is the black rectangle between the menu bar and the input row. Its left edge is x+4, and the vertical scroll bar takes
 * the last SB_W columns of pixels, so the text itself has (width - 8 - SB_W) pixels: term_vis_cols() cells of FONT_CELL each. */
static inline int term_output_y(void) { return term_win.y + TITLEBAR_H + MB_H + 4; }
int term_vis_cols(void);
int term_wrap_cols(void);
/* Is the horizontal bar needed? Yes when the longest stored line is wider than the window shows. It takes SB_W pixels off the
 * bottom of the black area (the text then has one row less -- the rows are derived from the height AFTER this). */
static inline int term_hbar_shown(void) { return term_max_len() > term_vis_cols(); }
static inline int term_output_h(void) { return term_input_y() - term_output_y() - 3 - (term_hbar_shown() ? SB_W : 0); }
static inline int term_output_hit(int px, int py) { return in_rect(px, py, term_win.x + 4, term_output_y(), term_win.w - 8, term_output_h()); }
static inline int term_hbar_y(void) { return term_output_y() + term_output_h(); }
int term_visible_rows(void);

/* ---------------------------------------------------------------- MiniShell's menu bar: the screen, the view, the tools, help */
#define TERM_MENU_N 4
extern const mb_menu_t term_menus[TERM_MENU_N];

void term_menu_action(int menu, int item);

void draw_terminal_window(void);

#endif
