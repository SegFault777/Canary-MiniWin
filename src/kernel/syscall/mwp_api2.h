/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_MWP_API2_H
#define MW_MWP_API2_H
#include "kernel/types.h"
#include "sdk/include/mwp_abi.h"
#include "ui/icon16.h"

/* Is the program that is running right now one in a WINDOW (so that present / key_poll / sleep hand the CPU back to the desktop)? A program started by
 * `run -f` (pw_run_fullscreen) is also a pw_cur, but owns the whole screen and the keyboard and mouse, and never yields. */
#define PW_WINDOWED() (pw_cur && !pw_cur->fullscreen)

/* mwp_api2.h -- the kernel's side of the syscall table's version-2 functions (layout: sdk/include/mwp_abi.h; the program's
 * view of them: sdk/include/miniwin.h and sdk/README.md).
 *
 * Each function here is a thin, defensive wrapper: a program is ring-0 code nobody reviewed, so every pointer and length it
 * passes is checked as far as a flat address space allows (non-null, sizes capped) and every filesystem error is mapped to a
 * negative number the program can pass to err_text. What a wrapper CANNOT do is stop a program from writing anywhere it likes
 * with its own pointers -- that needs paging (see mm.h's "what it is not").
 *
 * Memory: mem_alloc hands out kernel-heap blocks and remembers them (64 per program run). When the program returns, mwp_run()
 * calls mwp_api2_release() and every block still held is freed -- a leaking program cannot slowly eat the heap of the OS.
 * Needs (included before this): mm.h, vfs.h, rtc.h, delay.h, sysinfo.h, serial.h, ui/icon16.h, ui/widgets.h, mouse.h, font_ko.h,
 * apps/minifiles.h (fx_resync_desktop: a file written into /home/docs or /progs must show up on the desktop). */

#define MWP_ALLOC_CAP (4u * 1024u * 1024u)            /* one run may hold at most 4 MB */

u32 mwp_sys_mem_free_kb(void);

int mwp_sys_file_size(const char *path);
int mwp_sys_file_read(const char *path, void *buf, u32 max);
int mwp_sys_file_write(const char *path, const void *data, u32 len);
int mwp_sys_file_delete(const char *path);
int mwp_sys_dir_make(const char *path);
typedef struct { mw_dir_cb cb; void *ctx; int count; int in_mnt; int vol; } mwp_ls_t;

int mwp_sys_dir_list(const char *path, mw_dir_cb cb, void *ctx);
const char *mwp_sys_err_text(int err);

u32 mwp_sys_ticks_ms(void);
void mwp_sys_sleep_ms(u32 ms);
void mwp_sys_time_now(mw_time_t *t);
/* The keyboard and the mouse share ONE output buffer (the i8042's): while a mouse byte sits there, keyboard_poll_key() sees it
 * and refuses to read, so a program that only watched the keys would go deaf after the first mouse click. The kernel's own main
 * loop polls both for that reason; a program has no such loop, so BOTH of its input calls (key_poll and mouse_poll) drain the
 * mouse first and keep the pointer's position and buttons for whenever mouse_poll is asked. */
int mwp_sys_menu_popup(int x, int y, const char *items);     /* ui/ctxmenu_actions.h: it needs the pop-up menu engine, which comes later */

int mwp_sys_mouse_poll(int *x, int *y, int *buttons);
int mwp_sys_key_poll(void);
void mwp_sys_present(void);
void mwp_sys_set_title(const char *s);
void mwp_sys_icon16(int x, int y, int icon);
void mwp_sys_icon12(int x, int y, int icon);
int  mwp_sys_text_width(const char *s);
void mwp_sys_bevel(int x, int y, int w, int h, int pressed);
void mwp_sys_button(int x, int y, int w, int h, const char *label, int pressed);
void mwp_sys_window_frame(int x, int y, int w, int h, const char *title, int icon);
void mwp_sys_log(const char *s);

u32 mwp_sys_rand32(void);

/* ---------------------------------------------------------------- version 3: clipboard, window, theme, sound */
int mwp_sys_clip_get(void *buf, u32 max);
int mwp_sys_clip_set(const void *data, u32 len);
void mwp_sys_set_size(int cw, int ch);
void mwp_sys_set_icon(const u32 *argb16);
u32 mwp_sys_theme_color(int id);
void mwp_sys_beep(u32 hz, u32 ms);

typedef char mw_assert_mwi_icons[(MWI_DOC == IC_DOC && MWI_FOLDER == IC_FOLDER && MWI_FOLDER_OPEN == IC_FOLDER_OPEN && MWI_PC == IC_PC && MWI_HTML == IC_HTML &&
                                  MWI_FILES == IC_FILES && MWI_WARNING == IC_WARNING && MWI_UP == IC_UP && MWI_TERMINAL == IC_TERM && MWI_PROGRAM == IC_PROG) ? 1 : -1];

void r3_init(void);                                           /* src/arch/i386/context/ring3.h: the int 0x80 gate of ring-3 programs */
/* Fills in everything added in ABI version 2 (mwp_init() has already done version 1's). */
void mwp_api2_init(void);

#endif
