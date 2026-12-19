/* SPDX-License-Identifier: GPL-3.0-only */
/* windows.c -- the definitions of apps/notepad/windows.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "apps/notepad/windows.h"
#include "apps/web/ctx.h"                 /* web_activate() */
#include "drivers/console/vga.h"
#include "drivers/input/hangul_ime.h"
#include "kernel/types.h"
#include "lib/lang/lang.h"
#include "ui/theme.h"
#include "ui/window.h"

notepad_t *notepads;            /* NOTEPAD_MAX windows, from the heap (boot_heap_init in sys/boot.h): 33 KB that no longer sit in .bss */

notepad_t *active_np = 0;   /* set in kernel_boot once the heap holds the windows */

int win_is_open(int id) {
    if (DLG_IS(id)) return dlg_wins[id - WIN_ID_DLG].open;
    if (id == WIN_ID_SETTING) return setting.open;
    if (WEB_IS(id)) return web_wins[id - WIN_ID_WEB].open;
    if (TERM_IS(id)) return term_wins[id - WIN_ID_TERMINAL].open;
    if (FILES_IS(id)) return files_wins[id - WIN_ID_FILES].open;
    if (PW_IS(id)) return pw_wins[id - WIN_ID_PROG].open;
    return notepads[id].win.open;
}

int win_is_minimized(int id) {
    if (DLG_IS(id)) return dlg_wins[id - WIN_ID_DLG].minimized;
    if (id == WIN_ID_SETTING) return setting.minimized;
    if (WEB_IS(id)) return web_wins[id - WIN_ID_WEB].minimized;
    if (TERM_IS(id)) return term_wins[id - WIN_ID_TERMINAL].minimized;
    if (FILES_IS(id)) return files_wins[id - WIN_ID_FILES].minimized;
    if (PW_IS(id)) return pw_wins[id - WIN_ID_PROG].minimized;
    return notepads[id].win.minimized;
}

window_t *win_ptr(int id) {
    if (DLG_IS(id)) return &dlg_wins[id - WIN_ID_DLG];
    if (id == WIN_ID_SETTING) return &setting;
    if (WEB_IS(id)) return &web_wins[id - WIN_ID_WEB];
    if (TERM_IS(id)) return &term_wins[id - WIN_ID_TERMINAL];
    if (FILES_IS(id)) return &files_wins[id - WIN_ID_FILES];
    if (PW_IS(id)) return &pw_wins[id - WIN_ID_PROG];
    return &notepads[id].win;
}

/* z_order[0..z_count-1] lists every currently-OPEN window id, back
 * (bottom) to front (top). Closing a window removes it; clicking one
 * (or opening/restoring it) moves it to the end, i.e. the front -- the
 * entire "clicking a window brings it to the front" feature is just
 * these three tiny functions plus render_frame() drawing in this order
 * and the click-handler hit-testing in reverse. */
int z_order[WIN_SLOTS];

int z_count = 0;

void win_z_remove(int id) {
    for (int i = 0; i < z_count; i++) {
        if (z_order[i] == id) {
            for (int j = i; j < z_count - 1; j++) z_order[j] = z_order[j + 1];
            z_count--;
            return;
        }
    }
}

/* 1.1-alpha-14: a window never starts (or comes back) bigger than the screen. The default sizes were made for 640x480; on a 320x200
 * screen (src/arch/i386/boot/stage2.asm, Control Panel > Display) they are cut down to what fits above the task bar and moved back onto the screen.
 * The size to restore to is cut the same way, so un-maximising cannot bring the overhang back. A no-op at 640x480. */
static void win_fit_axis(int *pos, int *len, int limit) {
    if (*len > limit) *len = limit;
    if (*pos + *len > limit) *pos = limit - *len;
    if (*pos < 0) *pos = 0;
}

void win_fit_screen(window_t *w) {
    win_fit_axis(&w->restore_x, &w->restore_w, VGA_WIDTH);
    win_fit_axis(&w->restore_y, &w->restore_h, VGA_HEIGHT - TASKBAR_H);
    if (w->maximized) return;                                       /* (the maximised rectangle is the screen already) */
    win_fit_axis(&w->x, &w->w, VGA_WIDTH);
    win_fit_axis(&w->y, &w->h, VGA_HEIGHT - TASKBAR_H);
}

void win_z_raise(int id) {
    if (WEB_IS(id)) web_activate(id);                   /* raising a MiniWeb window makes it the owner of the web engine (apps/web/ctx.h) */
    win_z_remove(id);
    z_order[z_count++] = id;
    win_fit_screen(win_ptr(id));
    if (!DLG_IS(id)) {                                  /* a window with a question open never gets in front of it: the dialog follows its owner up */
        for (int s = 0; s < DLG_MAX; s++)
            if (dlg_wins[s].open && dlg_owner_id(s) == id) { win_z_remove(WIN_ID_DLG + s); z_order[z_count++] = WIN_ID_DLG + s; }
    }
}

/* Window-drag state: which window id is being dragged by its title bar (-1 = none) and the offset from its top-left corner to the point that
 * was grabbed, so it follows the pointer without its corner snapping to it. One mechanism for every window and every dialog (ui/input.h moves it). */
int dragging_id = -1;

int drag_offset_x = 0;

int drag_offset_y = 0;

int pressed_btn_kind = BTN_NONE;

int pressed_btn_win = -1;   /* which window id this press belongs to (WIN_ID_SETTING or a notepad index) */

/* Separate from z-order on purpose: z-order is about on-screen stacking
 * of VISIBLE windows, while this is purely "what order were things
 * minimized in," used only to lay out taskbar pills left-to-right in
 * that order. A window keeps its z-order slot while minimized (so
 * restoring puts it back where clicking-to-focus would), but it has no
 * on-screen rect to stack while minimized, hence the separate concept. */
static u32 minimize_seq[WIN_SLOTS];

static u32 next_minimize_seq = 1;

void win_minimize(int id) {
    window_t *w_ = win_ptr(id);
    w_->minimized = 1;
    minimize_seq[win_slot(id)] = next_minimize_seq++;
}

void win_restore(int id) {
    win_ptr(id)->minimized = 0;
    win_z_raise(id); /* restoring a window also focuses it, like real WMs do */
}

/* Actual body of ime_cycle_next(), forward-declared above -- now that
 * notepad_t exists, it can flush a syllable mid-switch into whichever
 * window currently has keyboard focus. */
void ime_cycle_next(void) {
    for (int step = 1; step <= IME_COUNT; step++) {
        int candidate = (current_ime + step) % IME_COUNT;
        if (ime_enabled[candidate]) {
            if (candidate != current_ime && ko_ime_is_composing() && active_np) {
                ko_ime_commit(active_np->text_buf, &active_np->text_len, sizeof(active_np->text_buf));
            }
            current_ime = candidate;
            return;
        }
    }
}

