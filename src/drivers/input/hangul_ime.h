/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef HANGUL_IME_H
#define HANGUL_IME_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "gfx/font/font_ko.h"

/* This is the part where we stop pretending a keyboard driver is simple.
 * Korean isn't "one key, one character" like English -- you type
 * individual consonants and vowels (자모, jamo) and they glue together
 * into syllable blocks in real time. Get the state machine below wrong
 * and you get garbage instead of "안녕하세요." No pressure.
 *
 * ============================================================
 * Standard 2-beolsik (두벌식) keyboard layout: maps the ASCII letter our
 * keyboard driver already decodes (post-shift) to a jamo index. This is
 * the same layout basically every Korean keyboard/IME uses, so if you
 * know how to type Korean already, your fingers already know this.
 *
 * Index numbering matches Unicode's canonical Hangul jamo order, so these
 * indices plug directly into ko_compose_codepoint() in font_ko.h:
 *   initial (0-18): ㄱㄲㄴㄷㄸㄹㅁㅂㅃㅅㅆㅇㅈㅉㅊㅋㅌㅍㅎ
 *   medial  (0-20): ㅏㅐㅑㅒㅓㅔㅕㅖㅗㅘㅙㅚㅛㅜㅝㅞㅟㅠㅡㅢㅣ
 *   final   (0-27): (none)ㄱㄲㄳㄴㄵㄶㄷㄹㄺㄻㄼㄽㄾㄿㅀㅁㅂㅄㅅㅆㅇㅈㅊㅋㅌㅍㅎ
 * ============================================================ */

/* Smashes two medial (vowel) indices typed back to back into one complex
 * vowel, e.g. ㅗ(8)+ㅏ(0)->ㅘ(9). Returns -1 if that pair just doesn't go
 * together (most pairs don't -- only these seven combos are real). */
static inline int ko_combine_medial(int base, int add) {
    if (base == 8  && add == 0)  return 9;   /* ㅗ+ㅏ->ㅘ */
    if (base == 8  && add == 1)  return 10;  /* ㅗ+ㅐ->ㅙ */
    if (base == 8  && add == 20) return 11;  /* ㅗ+ㅣ->ㅚ */
    if (base == 13 && add == 4)  return 14;  /* ㅜ+ㅓ->ㅝ */
    if (base == 13 && add == 5)  return 15;  /* ㅜ+ㅔ->ㅞ */
    if (base == 13 && add == 20) return 16;  /* ㅜ+ㅣ->ㅟ */
    if (base == 18 && add == 20) return 19;  /* ㅡ+ㅣ->ㅢ */
    return -1;
}

#define KO_INITIAL_IEUNG 11 /* the silent "filler" initial we sneak in
                              * when a vowel gets typed with nothing in
                              * front of it (type just "ㅏ" and you should
                              * see "아", not a lone floating vowel) --
                              * exactly what every real Hangul IME does. */

/* ============================================================
 * Composition state -- whatever syllable is currently half-built.
 * kernel.c only ever talks to this through ko_ime_feed_key() and
 * ko_ime_backspace() below; it doesn't (and shouldn't) poke these fields
 * directly. Keep it that way.
 *
 * Whether Hangul composition is ACTIVE right now (as opposed to just
 * available) is a separate question, decided by kernel.c's IME system
 * (current_ime / ime_enabled[], driven by Right Alt and SETTING.MWP's
 * IME picker) -- this file doesn't know or care which language is
 * "selected," it just knows how to build a syllable once asked to. */
extern int ko_cur_initial;
extern int ko_cur_medial;
extern int ko_cur_final;

static inline int ko_ime_is_composing(void) {
    return ko_cur_initial != -1;
}

/* Whatever codepoint should be shown RIGHT NOW for the syllable in
 * progress (or just a lone jamo if that's all we've got so far), or -1
 * if there's nothing going on. */
static inline int ko_ime_preview_codepoint(void) {
    if (ko_cur_initial == -1) return -1;
    if (ko_cur_medial == -1) return ko_jamo_cp_for_initial[ko_cur_initial];
    int f = (ko_cur_final == -1) ? 0 : ko_cur_final;
    return ko_compose_codepoint(ko_cur_initial, ko_cur_medial, f);
}

static inline void ko_ime_reset(void) {
    ko_cur_initial = -1;
    ko_cur_medial = -1;
    ko_cur_final = -1;
}

/* Bolts a finished syllable's UTF-8 bytes (3 of them) onto the end of
 * buf, staying under maxlen like a responsible adult. Updates *len.
 * Returns 1 if something actually got written, 0 if there was nothing to
 * write or no room left. */
static inline int ko_emit_utf8(char *buf, u32 *len, u32 maxlen, int cp) {
    if (cp < 0) return 0;
    if (*len + 3 > maxlen) return 0;
    buf[(*len)++] = (char)(0xE0 | (cp >> 12));
    buf[(*len)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
    buf[(*len)++] = (char)(0x80 | (cp & 0x3F));
    return 1;
}

void ko_ime_commit(char *buf, u32 *len, u32 maxlen);

/* Feeds one already-decoded ASCII key (post-shift, straight from
 * keyboard_poll_key()) into the composition state machine. If the key
 * isn't on the 2-beolsik layout at all, whatever was mid-composition
 * gets flushed first and this returns 0 so the caller deals with the key
 * like normal (space, backspace, punctuation, someone typing English
 * without remembering to hit F7 first, etc). If it IS a jamo key, it's
 * consumed right here and this returns 1. `buf`/`len`/`maxlen` are the
 * document's text buffer, used whenever a syllable needs to get flushed. */
int ko_ime_feed_key(char c, char *buf, u32 *len, u32 maxlen);

/* Undoes one step of whatever's being composed (final first, then
 * medial, then initial), same as any real IME's backspace. Returns 1 if
 * it ate the backspace (something WAS being composed), 0 if there was
 * nothing going on and the caller should just do a plain buffer
 * backspace instead. */
int ko_ime_backspace(void);

#endif
