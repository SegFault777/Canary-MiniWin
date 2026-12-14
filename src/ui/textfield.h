/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_TEXTFIELD_H
#define MW_UI_TEXTFIELD_H
#include "kernel/types.h"

/* ui/textfield.h -- the one single-line text field of the OS (1.1-alpha-14). Notepad got a caret and a selection first (apps/notepad/edit.h);
 * this is the same thing for every one-line box: MiniFiles' rename box, MiniWeb's address bar, MiniShell's command line and Notepad's Save As.
 * The text lives in a plain NUL-terminated buffer the OWNER keeps (so the old code that reads it keeps working); the field itself is only a
 * caret, an anchor (the other end of the selection) and where it was last drawn:
 *
 *     static char name[32]; static tf_t name_tf;
 *     tf_key(&name_tf, name, sizeof name, TF_NAME, k)             -- a key: typing, Backspace, Delete, arrows, Home/End (Shift extends),
 *                                                                    Ctrl+A / C / X / V; returns 1 when the field used the key (Enter/Esc: 0)
 *     tf_draw(&name_tf, name, TF_NAME, x, y, w, 0, focused, fg)  -- text, selection and caret, KERNED like every other label
 *     tf_mouse_down(&name_tf, name, TF_NAME, mx, shift)          -- click = caret there; dragging (tf_poll_drag) extends the selection
 *
 * Positions are BYTE indexes on character boundaries (a Hangul syllable is 3 bytes). Widths are measured with font_width_k() -- the same
 * kerning that paints the text (Hangul: one full cell) -- and every x is "the width of what comes before it", so the caret, the highlight and a click always agree
 * with the pixels (tf_x() adds the kern between the two letters at a boundary, which a cut-off prefix width does not contain). Drawing
 * scrolls sideways to keep the caret visible and clips to the box.
 *
 * HANGUL IME. With Korean selected (Right Alt) the keys go through hangul_ime.h like in Notepad. The syllable being composed is kept IN the
 * buffer, right before the caret, as a real 3-byte character that is replaced on every key (t->live = 3): drawing, caret, width and the
 * owner reading the buffer (Enter) therefore all just work, and "committing" is only forgetting that it is live (ko_ime_reset()). A mouse
 * click, an arrow key, Enter, the right-click menu and Right Alt all commit (tf_ime_flush()). Typing over a selection replaces it when the
 * composition starts. The owner keeps a separate length next to some buffers: tf_key() takes a `sync` function that refreshes it after
 * every change (tf_ime_flush() changes no text: the live bytes are already in it). TF_NOKO / TF_PASS fields have no IME: the letters are
 * typed as Latin. Pasted Hangul is kept unless the flags say no.
 *
 * Needs font.h (kerning), font_ko.h (UTF-8 lengths), clipboard.h, keyboard.h, vga.h (clip rectangle) and the theme. */

typedef struct { u32 caret, anchor; int scroll, ox; u8 drag, live; } tf_t;     /* ox = screen x of byte 0 as last drawn (clicks use it); live = bytes of IME syllable before the caret (0 or 3) */

#define TF_ASCII 0      /* any printable ASCII */
#define TF_NAME  1      /* file-name characters only: letters, digits and . _ - , ( ) space, plus Hangul (what mwfs_name_ok() takes) */
#define TF_PASS  2      /* shown as stars; cannot be cut or copied (and has no Hangul IME) */
#define TF_NOKO  4      /* no Hangul: no IME and pasted Hangul is dropped */
/* The lead text of a field (a prompt) in colours: its first bytes[0] bytes are drawn in color[0], the next bytes[1] in color[1] ..., what is left in the field's own colour. */
typedef struct { int n; int bytes[5]; u32 color[5]; } tf_spans_t;

#define TF_DISP_MAX 192 /* the longest buffer a field can show (the biggest one is the command line, 121) */

static inline u32 tf_len(const char *b) { u32 n = 0; while (b[n]) n++; return n; }
static inline int tf_ko(int fl) { return !(fl & (TF_NOKO | TF_PASS)); }                /* may this field hold Hangul? */
/* Is s[0..3) one Hangul syllable (U+AC00..D7A3) or compatibility jamo (U+3131..318E) in UTF-8? (the only multi-byte text the fonts can draw) */
int tf_hangul3(const char *s, u32 avail);

static inline u32 tf_lo(const tf_t *t) { return t->caret < t->anchor ? t->caret : t->anchor; }
static inline u32 tf_hi(const tf_t *t) { return t->caret < t->anchor ? t->anchor : t->caret; }
static inline int tf_has_sel(const tf_t *t) { return t->caret != t->anchor; }
/* The owner may rewrite the buffer behind our back (a page was loaded, a command ran): keep both ends inside it and on a boundary. */
void tf_fix(tf_t *t, const char *b);
static inline void tf_to_end(tf_t *t, const char *b) { t->caret = t->anchor = tf_len(b); t->scroll = 0; }
static inline void tf_select_all(tf_t *t, const char *b) { t->anchor = 0; t->caret = tf_len(b); }

void tf_del_sel(tf_t *t, char *buf);

void tf_copy(tf_t *t, const char *buf, int fl);
void tf_cut(tf_t *t, char *buf, int fl);
/* Pastes the first line of the clipboard. */
void tf_paste(tf_t *t, char *buf, u32 cap, int fl);

/* Commits whatever syllable is live (its bytes are already in the text: it just stops being replaceable) and ends the composition. Called on a
 * click, Right Alt, Enter, the right-click menu, and by tf_key() for every key that is not typing. */
void tf_ime_flush(void);

/* A key. Returns 1 when the field used it, 0 for the ones that are the owner's business (Enter, Esc, Up, Down, Tab, other Ctrl keys).
 * `sync` (may be 0) is called after any change so an owner with a separate length variable can refresh it. */
int tf_key(tf_t *t, char *buf, u32 cap, int fl, int k, void (*sync)(void));

/* Paints the field's text in the box (x, y) .. w wide, FONT_CELL tall: lead (a prompt, or 0), the text, its selection (white on blue, only while
 * focused) and the caret. Scrolls sideways so the caret stays in view; clips to the box and puts the old clip back. */
void tf_draw(tf_t *t, char *buf, int fl, int x, int y, int w, const char *lead, int focused, u32 fg);
/* The same, with the lead drawn in the colours of `sp` (0 = all in fg). */
void tf_draw_spans(tf_t *t, char *buf, int fl, int x, int y, int w, const char *lead, int focused, u32 fg, const tf_spans_t *sp);

void tf_mouse_down(tf_t *t, char *buf, int fl, int mx, int shift);
/* Called every frame with the pointer and the left button: extends the selection while it is held, lets go when it is not. */
void tf_poll_drag(int mx, int left_now);

#endif
