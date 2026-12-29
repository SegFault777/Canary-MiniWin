/* SPDX-License-Identifier: GPL-3.0-only */
/* compose.c -- the definitions of ui/compose.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "ui/desk.h"
#include "ui/compose.h"
#include "ui/desktop_color.h"
#include "apps/minifiles.h"
#include "apps/notepad/draw.h"
#include "apps/notepad/file_menu.h"
#include "apps/notepad/menus.h"
#include "apps/notepad/windows.h"
#include "apps/oobe.h"
#include "apps/progwin.h"
#include "apps/setting.h"
#include "apps/setting_display.h"
#include "apps/terminal.h"
#include "apps/web/ctx.h"
#include "apps/web/view.h"
#include "drivers/console/vga.h"
#include "gfx/font/font.h"
#include "gfx/font/font_ko.h"
#include "ui/clock.h"
#include "ui/clock_popup.h"
#include "ui/ctxmenu.h"
#include "ui/cursor.h"
#include "ui/desktop_files.h"
#include "ui/dialog.h"
#include "ui/icons.h"
#include "ui/menubar.h"
#include "ui/startmenu.h"
#include "ui/taskbar.h"
#include "ui/theme.h"
#include "ui/window.h"

/* ============================================================
 * Frame composition
 * ============================================================ */
static void draw_status_line(const char *msg) {
    ko_draw_mixed_string(5, VGA_HEIGHT - TASKBAR_H - FONT_CELL - 2, msg, desktop_fg);
}

void render_frame(int mouse_x, int mouse_y, const char *status_msg) {
    dlg_poll();                                     /* the questions that were asked or answered since the last frame open or close their windows (ui/dialog.h) */
    disp_tick();                                    /* the "Keep this screen size?" question: the first look at the boot sector, the countdown */
    oobe_tick();                                    /* the first frame: the first-run setup or the logon prompt, if this system needs one (apps/oobe.h) */
    if (pm_open && pm_help()) status_msg = pm_help();   /* the item under the pointer explains itself in the status line */
    bb_fillrect(0, 0, VGA_WIDTH, VGA_HEIGHT, DESKTOP_COLOR_BG);

    draw_desktop_icon_install();                     /* live disc only */
    desk_draw();                                     /* /usr/desk */

    if (status_msg) draw_status_line(status_msg);

    /* Bottom-to-top through z_order -- whatever was clicked/opened most
     * recently was raised to the end of this list, so it naturally gets
     * drawn last (i.e. on top) with zero extra bookkeeping here. */
    for (int i = 0; i < z_count; i++) {
        int id = z_order[i];
        if (!win_is_open(id) || win_is_minimized(id)) continue;
        if (id == WIN_ID_SETTING) {
            draw_setting_window();
        } else if (WEB_IS(id)) {
            if (id == web_id()) draw_web_window();          /* the owner of the web engine is alive ... */
            else web_draw_inactive(id);                     /* ... the other MiniWeb windows show the picture they had (apps/web/ctx.c) */
        } else if (TERM_IS(id)) {
            int keep = term_push(id);                      /* each MiniShell is drawn as itself; the active one is the active one again afterwards */
            draw_terminal_window();
            term_pop(keep);
        } else if (FILES_IS(id)) {
            int keep = files_push(id);                     /* each MiniFiles is drawn as itself; the active one is the active one again afterwards */
            draw_files_window();
            files_pop(keep);
        } else if (PW_IS(id)) {
            pw_select(id);
            draw_prog_window();
        } else if (DLG_IS(id)) {
            dlg_draw(id - WIN_ID_DLG, mouse_x, mouse_y);       /* a question: its own window, above its owner */
        } else {
            active_np = &notepads[id];
            draw_window();
            mb_draw_drop(id, active_np->win.x, active_np->win.y, np_menus, NP_MENU_N);
        }
    }

    draw_taskbar();
    /* drawn after the taskbar (and after every document window above) so
     * it sits on top of all of them -- popups always win the z-order
     * argument */
    if (start_menu_open) draw_start_menu(mouse_x, mouse_y);
    if (clock_popup_open) draw_date_popup();
    if (pm_open) draw_popup_menu();                  /* the right-click menu is above everything but the pointer */
    if (oobe_open) oobe_draw();                      /* the setup / logon covers the whole screen */
    desk_draw_drag(mouse_x, mouse_y);                /* an icon being dragged, above everything but the pointer */
    draw_cursor(mouse_x, mouse_y);

    vga_present();
}

