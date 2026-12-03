/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_SETTING_MOUSE_H
#define MW_APPS_SETTING_MOUSE_H
#include "kernel/types.h"

/* apps/setting_mouse.h -- the Control Panel's "Mouse Properties" sheet (1.1-alpha-14), drawn like the Windows 95 one: four tabs, and OK / Cancel / Apply.
 *
 *   Buttons   Right-handed / Left-handed (the physical buttons really are swapped: mouse.h mouse_left_handed), what each button does, the picture of the mouse
 *             with the primary button lit, the double-click speed slider and the TEST AREA (double-click the box: the jack-in-the-box pops up if you were
 *             fast enough for the speed that is set on the slider, whether or not it has been applied yet).
 *   Pointers  every pointer the OS has, by role, with its picture; the selected one is shown large at the top right. Roles the icon pack has no pointer for
 *             (Precision Select, Alternate Select) show a question mark. The Scheme box, Save As / Delete / Use Default / Browse are drawn but disabled: there
 *             are no pointer files to load and no schemes to save yet.
 *   Motion    Pointer speed (the slider has the four speeds of mouse.h) and Pointer trails (cursor_trail_n in ui/cursor.h: a check box and a length slider).
 *   General   the name of the mouse the OS found (and a disabled Change button).
 *
 * Like the Date/Time sheet (setting_dt.h) it edits a COPY of the settings (ms_p_*): Apply copies it into the live variables, OK applies and goes back to the
 * icons, Cancel throws the copy away. It is built from the shared UI modules -- the frame, tabs and OK / Cancel / Apply row of ui/sheet.h, the group boxes,
 * buttons, radio buttons and sliders of ui/controls.h, the list of pointers of ui/listbox.h -- and keeps only what is particular to a mouse: the
 * layout of each tab, the test area and the settings themselves. Included by apps/setting.h after setting_dt.h (it uses the window geometry). */

#include "mouse_pics.h"                /* the three 64x64 mouse pictures (tools/gen_mouse_pics.py) */

 

/* The pointer roles (Windows' own list), the OS's cursor for each, or -1 = the icon pack has none yet. */
typedef struct { const char *en, *ko; int cur; } ms_roles_s;

#define MS_ROLES ((int)(sizeof ms_roles / sizeof ms_roles[0]))
#define MS_ROW_H 26

/* The pieces of each tab (one function, so drawing and clicking can never disagree). */
typedef struct {
    int g1x, g1y, g1w, g1h;                                               /* Buttons: the Button configuration group */
    int r1x, r2x, ry;                                                     /*   its two radio buttons (13 px) */
    int g2x, g2y, g2w, g2h;                                               /*   the Double-click speed group */
    int sx, sy, sw;                                                       /*   the slider (Buttons) / the speed slider (Motion) */
    int tx, ty, tw, th;                                                   /*   the test area box */
    int s2x, s2y, s2w;                                                    /* Motion: the trail slider */
    int cbx, cby;                                                         /*   the "Show pointer trails" box */
    int g3x, g3y, g3w, g3h;                                               /*   the Pointer trail group */
    int lx, ly, lw, lh;                                                   /* Pointers: the list; its scroll bar is the right 16 px */
    int bx, by;                                                           /*   the buttons under the list */
    int ddx, ddy, ddw;                                                    /*   the scheme box */
    int pvx, pvy, pvw, pvh;                                               /*   the preview box */
} ms_lay_t;

void ms_open(void);

/* ---- the picture ---- */
void ms_draw(void);

void ms_release(int mx, int my);
/* While a slider is held the pointer drags it (called every frame by the input loop with the pointer and the left button). */
void ms_poll_drag(int mx, int left_now);
int ms_click(int mx, int my, u32 now);
/* The keyboard on the Pointers tab: Up/Down move the selection (and the list follows it). */
int ms_key(int k);
/* The wheel with the pointer over the Pointers list scrolls it (called from the input loop; 1 = used). */
int ms_wheel(int notches, int mx, int my);

#endif
