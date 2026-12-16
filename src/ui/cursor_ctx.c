/* SPDX-License-Identifier: GPL-3.0-only */
/* cursor_ctx.c -- the definitions of ui/cursor_ctx.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "ui/cursor_ctx.h"
#include "apps/notepad/edit.h"
#include "apps/notepad/file_menu.h"
#include "apps/notepad/windows.h"
#include "apps/progwin.h"
#include "apps/terminal.h"
#include "apps/web/state.h"
#include "apps/web/view.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/console/vga.h"
#include "lib/string/util.h"
#include "net/http/http.h"
#include "sdk/include/mwp_abi.h"
#include "ui/clock.h"
#include "ui/ctxmenu.h"
#include "ui/cursor.h"
#include "ui/menubar.h"
#include "ui/resize.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "web/layout.h"

static int cursor_resize_shape(int zone) {
    if (zone == (RESIZE_N | RESIZE_W) || zone == (RESIZE_S | RESIZE_E)) return MW_CURSOR_DIAG_NWSE;
    if (zone == (RESIZE_N | RESIZE_E) || zone == (RESIZE_S | RESIZE_W)) return MW_CURSOR_DIAG_NESW;
    if (zone == RESIZE_W || zone == RESIZE_E) return MW_CURSOR_HRESIZE;
    if (zone == RESIZE_N || zone == RESIZE_S) return MW_CURSOR_VRESIZE;
    return MW_CURSOR_ARROW;
}

int cursor_pick(int x, int y) {
    if (resizing_id >= 0) return cursor_resize_shape(resizing_zone);
    if (dragging_id >= 0) return MW_CURSOR_MOVE;
    if (cursor_busy) return cursor_busy == 2 ? MW_CURSOR_WAIT : MW_CURSOR_WAIT_ARROW;
    if (pm_open) {
        int inside; const pm_item_t *it = pm_pick(x, y, &inside);
        return (it && (it->fl & MBF_OFF)) ? MW_CURSOR_NO : MW_CURSOR_ARROW;
    }
    if (start_menu_open || clock_popup_open || y >= TASKBAR_Y) return MW_CURSOR_ARROW;
    int hit_id, zone = compute_hover_resize_zone(x, y, &hit_id);
    if (hit_id < 0) return MW_CURSOR_ARROW;
    if (zone != RESIZE_NONE) return cursor_resize_shape(zone);

    if (hit_id < NOTEPAD_MAX) {                                              /* Notepad: its text area */
        notepad_t *keep = active_np;
        active_np = &notepads[hit_id];
        int in = active_np->confirm_mode == CONFIRM_NONE && np_edit_hit(x, y);
        active_np = keep;
        return in ? MW_CURSOR_IBEAM : MW_CURSOR_ARROW;
    }
    if (TERM_IS(hit_id)) { int keep = term_push(hit_id); int in = term_input_hit(x, y); term_pop(keep); return in ? MW_CURSOR_IBEAM : MW_CURSOR_ARROW; }
    if (WEB_IS(hit_id) && hit_id != web_id()) return MW_CURSOR_ARROW;      /* a MiniWeb that does not own the web engine: nothing on it is alive */
    if (hit_id == web_id()) {
        if (web_urlbar_hit(x, y)) return MW_CURSOR_IBEAM;
        int fetching = web_resolving || http_client.state == HTTP_CONNECTING || http_client.state == HTTP_SENDING_REQUEST || http_client.state == HTTP_AWAITING_RESPONSE;
        int bx, by, bw, bh;
        web_body_geom(&bx, &by, &bw, &bh);
        if (web_page_ready && in_rect(x, y, bx, by, bw, bh)) {              /* over the page: a link or a control under the pointer? */
            int dx = x - bx, dy = y - by + web_scroll_px;
            for (int i = (int)L.n - 1; i >= 0; i--) {
                const rd_item_t *it = &RD_ITEMS[i];
                if (it->kind == DL_NONE || !it->ref) continue;
                if (dx < it->x || dx >= it->x + it->w || dy < it->y || dy >= it->y + it->h) continue;
                if (it->kind == DL_CTL && (it->aux == CTL_TEXT || it->aux == CTL_PASSWORD || it->aux == CTL_TEXTAREA)) return MW_CURSOR_IBEAM;
                return MW_CURSOR_HAND;
            }
        }
        return fetching ? MW_CURSOR_WAIT_ARROW : MW_CURSOR_ARROW;
    }
    if (PW_IS(hit_id)) { pw_select(hit_id); if (pw.used && !pw.finished && pw_client_hit(x, y)) return pw.cursor; }
    return MW_CURSOR_ARROW;
}

