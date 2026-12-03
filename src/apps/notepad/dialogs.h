/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_NOTEPAD_DIALOGS_H
#define MW_APPS_NOTEPAD_DIALOGS_H

/* apps/notepad/dialogs.h -- Notepad's File dropdown and the save/new confirm dialog (drawing).
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

void saveas_sync(void);
/* The Save As name box (where draw_confirm_dialog() puts it): a click in it moves the caret. */
int saveas_field_hit(int px, int py);
/* The contents of Notepad's question window: the frame, the title bar and the _ [] X buttons are drawn by the dialog's window (ui/dialog.h,
 * dlg_draw); this draws what is inside it, measured from the dialog's own corner (confirm_x/y). */
void draw_confirm_dialog(int mx, int my);

#endif
