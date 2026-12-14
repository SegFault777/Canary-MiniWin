/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_SYSCFG_H
#define MW_SYSCFG_H

/* syscfg.h -- the settings that outlive a restart, and who the user is (1.1-alpha-14).
 *
 * Until now only the screen size and the system font survived a restart (bits of the boot sector's byte 440); the language, the input methods, the desktop
 * colour and the time zone went back to their defaults every boot. They now live in /etc/SYSTEM.CFG, a few lines of text on the root volume:
 *
 *     oobe=1                 the machine has been set up (its presence keeps the first-run setup from showing)
 *     user=Name              the user's name (the logon prompt shows it, `whoami` says it)
 *     host=Name              the PC's name (MiniShell's prompt: user@Name:dir$; letters, digits, - and _; a file without it keeps "MiniWin")
 *     lang=ko                the language of the menus: en or ko
 *     ime_en=1 ime_ko=1 ime_cur=0     the input methods Right Alt cycles through, and the one in use
 *     desk=2                 the desktop colour (an index of setting_desk[], apps/setting.h)
 *     tz=NN dst=1            the time zone (an index of tz_zones[], tz.h) and "adjust for daylight saving"
 *
 * Every key is optional; a missing one keeps its default. The file is read once, at the first frame (oobe_tick(), apps/oobe.h), and written by the
 * first-run setup and -- through syscfg_touch() -- whenever Settings changes one of these values on a machine that has been set up.
 *
 * THE USER'S PASSWORD is /etc/USER.PWD, in the format of the root password (terminal.h): 16 bytes of salt and a SHA-256 hash stretched over 1000 rounds,
 * both in hex, never the password itself. No file = no password = no logon prompt. It is separate from the root password, which only MiniShell's
 * `root` command asks for.
 *
 * A LIVE DISC OR A FLOPPY is not an installation: it can not keep anything (the disc is read-only, RAM is gone at the next boot), so nothing is read
 * or written there, there is no first-run setup, and the user is simply "LIVE". Installing to a disk (the installer formats a fresh root volume, without
 * these files) is what makes the first boot of the installed system run the setup.
 * Needs vfs.h, tz.h, lang.h, terminal.h (the password hashing), setting.h (the desktop colours), blk.h, live.h. */

#define SYSCFG_FILE   "/etc/SYSTEM.CFG"
#define USERPWD_FILE  "/etc/USER.PWD"

/* 1 on a live disc or a floppy: nothing is kept, there is no setup, the user is LIVE. */
int sys_is_live(void);

/* Writes the file from the values in use now. 0 on a live disc (nothing to keep it on) or when the write fails. */
int syscfg_save(void);
/* Called by Settings after it changed the language, an input method, the desktop colour or the time zone: keeps the new value if the machine is set up. */
void syscfg_touch(void);

/* A user name must be printable ASCII or Hangul; anything else (a damaged file) is not used. */
int syscfg_name_ok(const char *s);
/* Reads the file and applies it. 0 = there is none (the machine has not been set up). */
int syscfg_load(void);

int upw_is_set(void);
int upw_check(const char *passwd);
/* Stores the password; an empty one removes the file (no password). 1 = done. */
int upw_store(const char *passwd);

#endif
