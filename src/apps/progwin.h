/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_PROGWIN_H
#define MW_APPS_PROGWIN_H
#include "arch/i386/mm/paging.h"
#include "drivers/console/vga.h"
#include "kernel/syscall/mwp.h"
#include "kernel/types.h"
#include "ui/theme.h"
#include "ui/window.h"

/* apps/progwin.h -- a .mwp running IN A WINDOW (1.1-alpha-11). `run NAME.mwp` (MiniShell), double-clicking a program on the desktop
 * and opening one in MiniFiles all start the program here; `run -f NAME.mwp` still gives it the whole screen the old way.
 *
 * THE IDEA. The OS has one CPU thread and no timer interrupt, so the program cannot be preempted -- but it does not have to be. It
 * runs as a COROUTINE: its own stack, started by mw_coro_switch() (coro.h), and it hands the CPU back at the three calls where a
 * well-behaved program waits anyway:
 *     sys.present()   "this frame is done"        -- the kernel blits the program's surface into the window
 *     sys.key_poll()  when nothing is waiting, or after a few polls in a row (a `while (!key_poll())` loop stays cooperative)
 *     sys.sleep_ms()  until the time has passed
 * The main loop (kmain) resumes the program once per pass, so it advances one frame per desktop frame and the desktop, the other
 * windows, the network and the mouse keep working while it runs. A program written for the full screen runs here UNCHANGED.
 *
 * WHERE IT DRAWS. Every drawing syscall ends in the kernel's bb_* functions, which write through the pointer `backbuf` (vga.h). While
 * the program runs, that pointer is aimed at the program's own 640x480 surface (a full-size one so that nothing it draws, however
 * wrong, can fall outside the allocation); the window shows the top-left part of it, the size of the client area, and that size is
 * what the program reads as sys.screen_w / screen_h -- resize the window and the program sees the new size on its next frame.
 *
 * LIMITS, said plainly:
 *  - ONE program window at a time: every .mwp is linked for the same load address (linker/i386/mwp_link.ld), so two cannot be in memory at
 *    once. (Per-program address spaces -- the paging that Ring 3 needs anyway -- is what lifts this.)
 *  - 1.1-alpha-15: every window is a TASK of the scheduler (src/kernel/sched/sched.rs): the timer interrupt takes a ring-3 program off the CPU when
 *    its quantum is used up, so one that loops without ever calling present/key_poll/sleep no longer freezes the desktop. A ring-0 program still
 *    yields only at its own call points, and one that writes through a wild pointer can still crash the OS. Closing the window kills the program on the spot, wherever it had stopped.
 *  - Runs in ring 0. Ring 3 is the next step; this file is what a ring-3 program window will reuse (surface, input queue, window).
 * Needs: coro.h, mm.h, mwp.h, ui/widgets.h, ui/icon16.h, the window system (windows.h's WIN_ID_PROG; window.h's pw_win). */

#include "kernel/rust.h"                      /* the scheduler's C interface (the Rust half, src/kernel/sched) */
#include "mm/heap/mm.h"                         /* MM_OWNER_PROG0: the frame manager's owner numbers */

#define PW_STACK_BYTES (128u * 1024u)         /* kernel code the program calls (file system, drawing) runs on this stack too */
#define PW_SURF_BYTES  ((u32)VGA_MAX_W * (u32)VGA_MAX_H * 4u)     /* the largest screen; a smaller one uses the first part */
#define PW_KEYQ        32

typedef struct {
    int used, finished;
    int sid;                                   /* its task in the scheduler (src/kernel/sched, the Rust half), -1 = none (a full-screen program is not scheduled) */
    char name[24];
    mwp_entry_fn entry;
    u32 *surface;                              /* VGA_WIDTH x VGA_HEIGHT pixels */
    u8  *stack, *stack_alloc;                  /* stack_alloc = the pages as allocated: the lowest one is the guard page under the stack */
    int  faulted; u32 fault_vec, fault_err, fault_eip, fault_cr2;   /* the CPU exception that stopped the program, if one did */
    u32  sp, caller_sp;                        /* saved stack pointers of the program and of the kernel while the other runs */
    short keyq[PW_KEYQ]; int kh, kt;           /* keys typed while the window had focus: bytes, and the negative KEY_UP .. KEY_DEL */
    int  cursor;                               /* the pointer shape the program asked for (MW_CURSOR_*), used while the pointer is over its window */
    int  mx, my, mb, mchg, capture;            /* the pointer in client coordinates; capture = a drag that began inside */
    int  spin;                                 /* key_poll calls since the program last yielded */
    int  slot;                                 /* its /progs slot (for its packed icon and title), -1 if unknown */
    int  fixed_icon;                           /* 1.1-alpha-13: an in-kernel window (the installer) names its title-bar icon here (ui/icon16.h id + 1; 0 = none) */
    char args[64];                             /* `run NAME args...`: the text after the name */
    u32  icon16[256]; int has_icon;            /* set at run time with sys.set_icon */
    mwp_mem_t mem;
    int  ring3;                                /* 1.1-alpha-14: the program runs in RING 3 (src/arch/i386/context/ring3.h): its own address space, int 0x80 system calls */
    int  compat;                               /* ... and was built the classic way: it reads its table at 0x8F0000, which is a page of stubs of its own (src/kernel/syscall/compat_rt.c) */
    u32  compat_phys, r3_entry;                /* the physical page behind that table page; where ring 3 starts running (the compat runtime's start, or the program itself) */
    int  abort_code;                           /* MW_SYS_ABORT: the program stopped itself (1 stack smashing, 2 invalid free) */
    int  fullscreen;                           /* started by `run -f`: owns the whole screen, no window, runs once to the end (pw_run_fullscreen) */
    as_t as;                                   /* its address space (ring 3): its own page directory, see paging.h */
    u32  slot_phys;                            /* the physical pages behind its copy of the loader slot (0x8F1000 ..), or of a large program */
    u32  slot_pages;
    char app_dir[64];                          /* the folder its file is in */
    char app_file[96];                         /* the file itself */
    u8  *ustack_alloc; u32 ustack_pages;       /* its user stack (ring 3): the pages as allocated, the lowest one is the (unmapped) guard page */
    struct { u32 p, pages, user; } ublk[MWP_ALLOC_MAX]; u32 ubytes;     /* its heap blocks: pages (+ a guard page) from p, and the address handed to the program */
} pw_t;

extern pw_t  pws[PW_MAX];
#define PW_OWNER() (MM_OWNER_PROG0 + (u32)pw_sel)   /* the frame manager's owner number of the program window `pw` means: its pages are charged to it and only it can give them back */
_Static_assert(MM_OWNER_PROG0 + PW_MAX <= MM_OWNERS, "the frame manager has fewer owners than there are program windows");
#define pw (pws[pw_sel])                       /* the program window pw_select() / pw_sel names -- every pw_* function below works on it */
extern pw_t *pw_cur;

/* The pixels behind a custom icon id (ui/icon16.h): a program's packed icon, or the one the running program set. */
const u32 *ic16_custom_ptr(int idx);
/* The icon id the program window and its task bar button show: set at run time > packed into the file > the generic program icon. */
int pw_icon_id(void);

/* ---------------------------------------------------------------- geometry */
static inline int pw_cx(void) { return pw_win.x + 1; }
static inline int pw_cy(void) { return pw_win.y + TITLEBAR_H + 2; }
static inline int pw_cw(void) { int w = pw_win.w - 2; return w > VGA_WIDTH ? VGA_WIDTH : (w < 1 ? 1 : w); }
static inline int pw_ch(void) { int h = pw_win.h - TITLEBAR_H - 3; return h > VGA_HEIGHT ? VGA_HEIGHT : (h < 1 ? 1 : h); }
static inline int pw_btn_close_x(void) { return win_btn_close_x(&pw_win, 2); }
static inline int pw_btn_max_x(void)   { return win_btn_max_x(&pw_win, 2); }
static inline int pw_btn_min_x(void)   { return win_btn_min_x(&pw_win, 2); }
static inline int pw_btn_y(void)       { return win_btn_y(&pw_win, 1); }
int pw_close_hit(int px, int py);
int pw_min_hit(int px, int py);
int pw_max_hit(int px, int py);
int pw_titlebar_drag_hit(int px, int py);
int pw_client_hit(int px, int py);

/* ---------------------------------------------------------------- the program's side of the three waiting calls */
/* Called from inside the program (through the syscall wrappers in mwp_api2.h): give the CPU back until the kernel resumes it. */
void mwp_sys_set_cursor(int kind);
void pw_yield(void);

void pw_push_key(int k);
int pw_pop_key(void);

/* ---------------------------------------------------------------- life cycle */
/* src/arch/i386/context/ring3.h, included much later (it needs the whole syscall layer): */
const char *r3_prepare(u32 loaded_bytes);
void r3_release(void);
void r3_run(void) __attribute__((noreturn));

/* A program window is a task of the scheduler: normal priority (level 1), a quantum of 5 ticks (5 ms) per turn. Interrupts are held off around the table. */
#define PW_PRIO    1u
#define PW_QUANTUM 5u

void pw_close(void);

const char *pw_launch_args(int slot, const char *name, const char *args);

/* 1.1-alpha-13: runs a function that is part of the KERNEL in the program window (the live disc's installer, apps/installer.h). It is a
 * coroutine exactly like a loaded .mwp -- same surface, same stack, same pw_yield() at the end of each frame, same title bar, task bar
 * button, minimise / maximise / close -- but it needs no file and may call kernel functions directly. Returns 0, or a sentence saying
 * why not. `icon` is a ui/icon16.h id for the title bar and the task bar. */
const char *pw_launch_fn(mwp_entry_fn entry, const char *title, int icon);

/* The title the task bar shows on the button of the program window (apps/... ui/taskbar.h). */
const char *pw_title(void);

int pw_running(void);
const char *pw_launch(int slot, const char *name);

/* The name a program's slot has in /progs (what the title bar shows). */
const char *prog_name_of(int slot);

const char *pw_step(int mx, int my, int left, int right);

/* `ps`: the scheduler's tasks (src/kernel/sched): which program window each is, what it is doing, its priority level (the base level in brackets
 * when the feedback rule moved it), the CPU time it has used and how many turns it has had. A task that burns its whole quantum every turn drops a
 * level; one that gives the CPU back early climbs again. */
void term_cmd_ps(void);
void pw_file_lock(const void *buf, u32 len);          /* around a program's file call; buf/len: its data, where it may be preempted (progwin.c) */
void pw_file_unlock(void);
const char *pw_kill(u32 id, char *name, u32 cap);   /* `kill <id>`: 0 = ended (its name in `name`), else why not */

/* `run -f` with memory protection (1.1-alpha-14): the program runs in ring 3 exactly like one in a window -- its own address space, int 0x80 -- but owns the
 * whole screen, keyboard and mouse and has no window; this returns when it ends (it never yields: present() just shows the frame). 0 = it could not
 * start (mwp_load_error says why). *notice = a sentence if it was stopped by a fault. */
int pw_run_fullscreen(int slot, const char *name, const char *args, const char **notice);

/* The CPU raised an exception (cpu_fault() in fatal.h calls this first). If a program in the window was running, stop it: record what
 * happened and switch back to the kernel's stack for good -- the stack the fault happened on (possibly the very one that overflowed) is
 * abandoned and freed by pw_close(). Returns 0 only when the fault was not the program's. */
int pw_fault(const u32 *f);

/* ---------------------------------------------------------------- drawing */
void draw_prog_window(void);

#endif
