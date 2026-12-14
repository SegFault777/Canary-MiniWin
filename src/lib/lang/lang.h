/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_SYS_LANG_H
#define MW_SYS_LANG_H

/* sys/lang.h -- system language + input-method state shared by Notepad, Setting and the keyboard path.
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* ============================================================
 * System language & IME (SETTING.MWP > SYSTEM)
 *
 * Two genuinely separate settings, even though today they both happen
 * to be a choice of exactly the same two languages:
 *   - sys_language: what language the OS CHROME (menus, dialogs, status
 *     bar) is drawn in. Doesn't affect what you can type.
 *   - ime_enabled[] / current_ime: which input method(s) Right Alt is
 *     allowed to cycle through while typing in Notepad. Doesn't affect
 *     what language the menus are in.
 * Mixing them up would mean you couldn't type English in a Korean-
 * language system or vice versa, which is exactly the annoying
 * limitation real operating systems learned not to have decades ago.
 * ============================================================ */
#define LANG_ENGLISH 0
#define LANG_KOREAN  1
extern int sys_language;
void syscfg_touch(void);        /* syscfg.h: keeps a changed setting for the next boot (called by Settings) */
#define SYS_USER_MAX  20
extern char sys_user[SYS_USER_MAX + 1];
#define SYS_HOST_MAX  16        /* the PC's name (apps/shell_prompt.h says what it may hold); the first-run setup asks for it, SYSTEM.CFG keeps it as host= */
extern char sys_host[SYS_HOST_MAX + 1];

#define IME_ENGLISH 0
#define IME_KOREAN  1
#define IME_COUNT   2
/* Both on by default -- matches the old F7/Right-Alt behavior, which
 * could always reach either language with no setup required. */
extern int ime_enabled[IME_COUNT];
extern int current_ime;

/* Right Alt cycles to the next ENABLED ime, in fixed order, wrapping
 * around. If only one box is checked in SETTING.MWP, the loop below
 * walks all the way around back to the one we started on and quietly
 * changes nothing -- same as real Windows with a single input method
 * installed: the key is still there, it just has nowhere to go.
 * (Defined further down, right after text_buf/text_len exist -- it
 * needs to flush a syllable into that buffer mid-switch.) */
void ime_cycle_next(void);

/* Called right after SETTING.MWP flips one of the IME checkboxes. If
 * the IME you were actively using just got unchecked, bump over to
 * whichever one is still enabled instead of leaving current_ime
 * pointing at a now-disabled option nobody can reach. */
void ime_ensure_current_enabled(void);

/* ------------------------------------------------------------
 * UI string table. Every bit of chrome text that isn't a literal
 * filename (NOTEPAD.MWP stays NOTEPAD.MWP in any language, same as it
 * would on real Windows) goes through here, so SETTING.MWP's Language
 * switch actually means something. Language *names* themselves
 * ("English", "한국어") are deliberately NOT in this table -- every
 * real language picker shows each language's own name in its own
 * script so you can find yours even if you can't currently read
 * whatever's selected.
 * ------------------------------------------------------------ */
typedef enum {
    STR_SYSTEM, STR_LANGUAGE, STR_IME,
    STR_FILE, STR_EDIT, STR_HELP,
    STR_SAVE_AS, STR_SAVE, STR_NEW,
    STR_YES, STR_NO,
    STR_SAVE_CHANGES, STR_BEFORE_CLOSING, STR_BEFORE_NEW,
    STR_SHUT_DOWN, STR_RESTART, STR_SAFE_TO_TURN_OFF,
    STR_DEFAULT_HINT,
    STR_NOTEPAD_OPENED, STR_SETTING_OPENED, STR_WEB_OPENED, STR_TERMINAL_OPENED,
    STR_NOTEPAD_MINIMIZED, STR_NOTEPAD_MAXIMIZED, STR_NOTEPAD_RESTORED,
    STR_SETTING_MINIMIZED, STR_SETTING_MAXIMIZED, STR_SETTING_RESTORED,
    STR_WEB_MINIMIZED, STR_WEB_MAXIMIZED, STR_WEB_RESTORED,
    STR_TERMINAL_MINIMIZED, STR_TERMINAL_MAXIMIZED, STR_TERMINAL_RESTORED,
    STR_FILES_OPENED, STR_FILES_MINIMIZED, STR_FILES_MAXIMIZED, STR_FILES_RESTORED,
    STR_SAVE_AS_COMING_SOON,
    STR_STORAGE_FULL_NOT_SAVED,
    STR_SAVE_FAILED, STR_FILE_DAMAGED, STR_FORM_TOO_LONG, STR_SEARCH_TOO_LONG,
    STR_SAVED_PREFIX,
    STR_SAVED_AND_CLOSED, STR_STORAGE_FULL_CLOSED_NOT_SAVED,
    STR_NEW_DOCUMENT_NOT_SAVED, STR_CLOSED_NOT_SAVED,
    STR_HANGUL_MODE_ON, STR_ENGLISH_MODE_ON,
    STR_IME_MIN_ONE,
    STR_ALL_NOTEPAD_WINDOWS_OPEN,
    STR_TIMEZONE,
    STR_FILE_NAME, STR_CANCEL, STR_BAD_FILE_NAME, STR_NAME_EXISTS, STR_SAVE_AS_CANCELLED,
    STR_COUNT
} ui_str_id;

extern const char *ui_strings_en[STR_COUNT];

extern const char *ui_strings_ko[STR_COUNT];

static inline const char *t(ui_str_id id) {
    return (sys_language == LANG_KOREAN) ? ui_strings_ko[id] : ui_strings_en[id];
}

/* One of two strings by the current language (menus and dialogs written inline; the big tables use t(STR_...)). */
#ifndef SKO
#define SKO(en, ko) (sys_language == LANG_KOREAN ? (ko) : (en))
#endif

#endif
