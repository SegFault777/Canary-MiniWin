/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_SETTING_FONT_H
#define MW_APPS_SETTING_FONT_H
#include "kernel/types.h"
#include "ui/sheet.h"

/* apps/setting_font.h -- Control Panel > Font (1.1-alpha-14): a Fonts folder in the manner of Windows 95.
 *
 * The installed faces (Galmuri 7, 9, 11, 11 Bold, 14) are shown as large icons with their names; the one in use says "System font". Click selects, a
 * double click (or File > Open, or Enter) opens a PREVIEW of the face -- its name, its size and some lines of sample text drawn in the face itself --
 * and "Use as System Font" (a button, and File > Use as System Font) makes it the font of the whole desktop at once (src/gfx/font/fontface.h). The choice is
 * kept in the boot sector, next to the screen size (setting_display.h), so it survives a restart; the live disc cannot keep it. The 7-pixel face asks
 * "use it anyway?" first: it is very small. Kerning, the other thing this page always did, is a check box.
 * On a 320 x 200 screen (a small page) the icons are replaced by a plain list. On the floppy image there is only one face: the page then shows it and
 * the button stays grey.
 * Built from ui/sheet.h (geometry), ui/controls.h (buttons, check box) and ui/listbox.h. */

#define FNT_ITEM_W 100
#define FNT_ITEM_H (42 + 2 * FONT_LINE_H)
#define FNT_BOTTOM 46                                  /* the strip under the list: a message line and the buttons */

/* The Add Fonts dialog (setting_addfont.h) is part of this page: its state and entry points are declared here, the code comes after. */
extern int afd_on;
void afd_open_dialog(const sheet_t *g);
void afd_draw(void);
int afd_click(int mx, int my, u32 now);
void afd_release(int mx, int my);
int afd_key(int k);

extern int fnt_sel;
extern int fnt_last_sel;

extern int fnt_view;
extern int fnt_warn;

extern const char *fnt_msg;

int fnt_idx(void);
void fnt_geo(sheet_t *g);
void fnt_open(void);

void fnt_open_preview(void);

#define FNT_ASK_W 262
#define FNT_ASK_H 84

int fnt_can_use(void);

void fnt_draw(void);
void fnt_ask_draw(void);

void fnt_apply(int idx);
void fnt_fire(int b);
void fnt_release(int mx, int my);
/* Is (mx,my) on the folder's list area (icons or plain list)? And which face is there, as a position in the list (a value of fnt_sel), or -1. */
int fnt_folder_hit(int mx, int my);
int fnt_item_at(int mx, int my);
int fnt_click(int mx, int my, u32 now);
/* Arrows move the selection, Enter opens the preview (or uses the face, in it), Esc backs out of the preview or the question. 1 = used. */
int fnt_key(int k);
void fnt_menu_action(int menu, int item);

#endif
