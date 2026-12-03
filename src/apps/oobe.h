/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_OOBE_H
#define MW_APPS_OOBE_H

/* apps/oobe.h -- the first-run setup ("out of the box experience") and the logon prompt (1.1-alpha-14).
 *
 * THE SETUP runs once, on the first boot of an INSTALLED system (the installer formats a fresh root volume: no /etc/SYSTEM.CFG yet, see syscfg.h).
 * A live disc or a floppy has no setup (nothing can be kept there): the user is simply "LIVE". Nine pages, each a question, Back and Next:
 *     Language -> Input methods -> License agreement -> User name -> Password (may stay empty) -> Desktop colour -> Screen size -> Time zone -> Date and time (Finish)
 * The look follows the Windows 98 first-run screens: the whole screen, a header with the name, a bar of four phases (Getting Started, License Agreement,
 * Your Account, Final Settings) with the current one in bold, a blue panel on the left whose pictures change with the phase, a dark red heading, the text, a
 * thin brown line and the gold Back / Next buttons at the bottom right.
 * THE LICENCE is the GNU GPL 3.0, whole: /etc/LICENSE.TXT (the English original) or, when the language chosen is Korean, /etc/LICENSE_KO.TXT (the Korean
 * translation); the installer copies both into the new root volume (os_inst.h). The setup does not go on until "I accept" is chosen.
 * The language, the input methods and the colour take effect at once (the pages after a choice are in the new language, the desktop colour shows in a small
 * preview); Finish writes /etc/SYSTEM.CFG and /etc/USER.PWD, sets the clock if the date or time was changed, and -- if another screen size was chosen --
 * restarts into it (Settings > Display's own mechanism: the boot byte, then the "Keep this screen size?" question). The screen sizes offered are the three
 * MiniWin has; the kernel cannot read the monitor's own resolution (the boot loader picks the VBE mode), so the one running now is preselected.
 *
 * THE LOGON PROMPT: on a set-up system whose user has a password (/etc/USER.PWD), a "Welcome" screen covers everything at boot until the password is typed.
 * No lock-out, no timeout: it is a door, not a vault (nothing stops someone who can write the disk).
 *
 * Both are modal: while oobe_open is 1 they own the mouse (oobe_mouse) and the keyboard (oobe_key), and oobe_draw() paints over everything.
 * Needs syscfg.h, textfield.h, controls.h, listbox.h, tz.h, rtc.h, setting.h / setting_display.h (colours, screen sizes), terminal.h (whoami). */

enum { OB_LANG, OB_IME, OB_LICENSE, OB_USER, OB_PASS, OB_DESK, OB_SCREEN, OB_ZONE, OB_DATE, OB_N };
enum { OBM_NONE = 0, OBM_SETUP, OBM_LOGON };

extern int oobe_open;

 

 

  

 

typedef struct { int dx, dy, dw, dh, lh, rowh, bx, by, cx, cw, cy, logo, bar, panel, hd; } ob_geo_t;

#define OB_BG   0xFFFFFF                               /* the page */
#define OB_INK  0x000000
#define OB_RED  0x800000                               /* the heading, dark red */
#define OB_LINE 0x8C6B2C                               /* the thin brown line above the buttons */

/* ---- the licence text, wrapped into lines for the box on the licence page ---- */
#define OB_LMAX 3200
 
  

void oobe_draw(void);

/* Once, at the first frame (after the system font was applied): a live disc or floppy has nothing to do; an installed system reads its settings and
 * either runs the setup (none yet) or asks for the password (there is one). */
void oobe_tick(void);

void oobe_mouse(int mx, int my, int clicked);
void oobe_key(int k);

#endif
