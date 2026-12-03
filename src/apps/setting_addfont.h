/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_SETTING_ADDFONT_H
#define MW_APPS_SETTING_ADDFONT_H
#include "kernel/types.h"
#include "ui/sheet.h"

/* apps/setting_addfont.h -- "Add Fonts", the dialog of Control Panel > Font > Install New Font (1.1-alpha-14), in the manner of Windows 95.
 *
 *   List of fonts:   the font files (.ttf .otf .ttc) of the open folder; a click selects or deselects one, Select All takes them all.
 *   Folders:         the open folder; double-click a folder to go into it, ".." to go up.
 *   Drives:          the system disk ("MiniWin") and every volume mounted under /mnt.
 *   Copy fonts to Fonts folder:  on, OK copies each .ttf into /lib/fonts (the system folder: the dialog may write there, a user in MiniFiles may not),
 *                    so the font stays after a restart; off, the font is listed by its path for this session only.
 *   OK installs the selected fonts (fonttf.h lists them, the Fonts folder shows them), Cancel / Esc leaves. Help says what to do. Network... is
 *   there and grey: MiniWin has no network folders.
 * A font is checked when it is installed: it must open as TrueType (an .otf with PostScript outlines does not). The dialog is modal over the Fonts
 * folder: it needs a window of about 300 x 230 pixels and does not open on the small 320 x 200 page. Built from ui/controls.h and ui/listbox.h.
 * Needs setting_font.h (its forward declarations and `fnt_*` state), fonttf.h, vfs.h. */

#define AFD_MAXF 64
#define AFD_MAXD 48
#define AFD_MAXV 8
#define AFD_BW   88                                    /* the button column */
#define AFD_NAME (MWFS_NAME_MAX + 1)

  
 
 

 

typedef struct {
    int dx, dy, dw, dh;                                /* the dialog */
    int rowh, lh;
    int fl_x, fl_y, fl_w, fl_h, fr;                    /* the font list and its rows */
    int bx, by;                                        /* the first button */
    int fd_x, fd_y, fd_w, fd_h, dr;                    /* the folder list */
    int dd_x, dd_y, dd_w, dd_h;                        /* the drive drop-down */
    int cb_x, cb_y;                                    /* the check box */
    int msg_y;
} afd_geo_t;

int afd_dims(int *w, int *h);

void afd_draw(void);

/* ---- events ---- */
void afd_open_dialog(const sheet_t *g);
void afd_fire(int b);
int afd_click(int mx, int my, u32 now);
void afd_release(int mx, int my);
int afd_key(int k);

#endif
