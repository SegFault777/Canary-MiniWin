/* SPDX-License-Identifier: GPL-3.0-only */
/* window.c -- the definitions of ui/window.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "ui/window.h"

window_t setting = {
    .open = 0, .minimized = 0, .maximized = 0,
    .x = SETTING_DEFAULT_X, .y = SETTING_DEFAULT_Y,
    .w = SETTING_DEFAULT_W, .h = SETTING_DEFAULT_H,
    .restore_x = SETTING_DEFAULT_X, .restore_y = SETTING_DEFAULT_Y,
    .restore_w = SETTING_DEFAULT_W, .restore_h = SETTING_DEFAULT_H,
};

window_t web_wins[WEB_MAX] = { WEB_WIN0(0), WEB_WIN0(1), WEB_WIN0(2), WEB_WIN0(3) };      /* each one opens a little lower and further right than the last */

int web_idx = 0;                                              /* the MiniWeb window that owns the web engine right now (apps/web/ctx.h) */

window_t term_wins[TERM_MAX] = { TERM_WIN0(0), TERM_WIN0(1), TERM_WIN0(2), TERM_WIN0(3) };      /* each one opens a little lower and further right than the last */

int term_sel = 0;                                            /* the ACTIVE MiniShell window: what `term_win` and the term_* names of apps/terminal.h mean right now */

window_t files_wins[FILES_MAX] = { FILES_WIN0(0), FILES_WIN0(1), FILES_WIN0(2), FILES_WIN0(3) };      /* each one opens a little lower and further right than the last */

int files_idx = 0;                                           /* the ACTIVE MiniFiles window: what `files_win` and the files_* / fx_* names of apps/minifiles.h mean right now */

window_t pw_wins[PW_MAX] = { PW_WIN0(0), PW_WIN0(1), PW_WIN0(2), PW_WIN0(3) };      /* each one opens a little lower and further right than the last */

int pw_sel = 0;                                              /* which program window the pw_* functions and the `pw` / `pw_win` names mean right now (pw_select) */

window_t dlg_wins[DLG_MAX];

int dlg_nat_w[DLG_MAX];

int dlg_nat_h[DLG_MAX];

