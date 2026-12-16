/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_WEB_CTX_H
#define MW_APPS_WEB_CTX_H
#include "kernel/types.h"

/* MiniWeb in several windows (1.1-alpha-15-u). The web engine (src/web/*) and MiniWeb (src/apps/web/*) are ONE set of state: the static variables of those files (linker/i386/link.ld
 * gathers them into one block, .webstate) and the engine's memory region (memmap.h MW_RD_BASE .. MW_RD_END, about 2.6 MB: DOM, style rules, display list, scratch). Every MiniWeb window has
 * a state of its own, but only one of them -- the OWNER, web_idx (ui/window.h) -- keeps it in the live place, where the engine works on it. The state of every other open window is put
 * away in memory taken from the page allocator; web_activate() swaps: the owner's state out, the new one's in. A window that does not own the engine shows the picture it had when it
 * stopped being the owner (a copy of its pixels, taken before the state went away) and is not alive (no loading, no scripts) until it is raised.
 * HR_BUF (the received response) and TCP / TLS / DNS are the network's, not the window's: a load belongs to the owner, and a load still running when another window is raised is stopped. */

void web_ctx_init(void);                 /* at boot, before MiniWeb ran: keeps the initial state of .webstate as the state of a new window */
int  web_open_window(void);              /* opens MiniWeb in the first closed slot, as its owner (and loads the home page); 0 when all WEB_MAX are open (the owner is raised then) */
void web_close_window(int id);           /* closes MiniWeb window `id`, gives its memory back, and hands the engine to another open one if there is one */
void web_activate(int id);               /* makes window `id` the owner (no-op for the owner, for a closed window, for anything that is not MiniWeb) */
void web_draw_inactive(int id);          /* draws a window that does not own the engine: the frame, and the picture kept for it */

#endif
