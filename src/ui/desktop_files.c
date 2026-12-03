/* SPDX-License-Identifier: GPL-3.0-only */
/* desktop_files.c -- the definitions of ui/desktop_files.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "ui/desktop_files.h"
#include "ui/desktop_color.h"
#include "apps/notepad/file_menu.h"
#include "fs/mwfs/fs.h"
#include "gfx/font/font.h"
#include "kernel/syscall/mwp_meta.h"
#include "kernel/types.h"
#include "ui/icons.h"

/* The n-th shortcut (0-based, documents then programs): its kind and slot, or 0 if there is no n-th. */
int desk_item(int n, int *kind, int *slot) {
    int k = 0;
    for (int i = 0; i < FS_MAX_FILES; i++) if (desktop_file_exists[i]) { if (k++ == n) { *kind = DESK_KIND_DOC; *slot = i; return 1; } }
    for (int i = 0; i < PROG_MAX_SLOTS; i++) if (desktop_prog_exists[i]) { if (k++ == n) { *kind = DESK_KIND_PROG; *slot = i; return 1; } }
    return 0;
}

/* Splits "NAME.EXT" into a label stem (<= 7 glyphs, "~" if cut) and the extension (<= 4 glyphs incl. the dot). */
static void desk_label(const char *name, char *stem, char *ext) {
    int dot = -1, n = 0;
    while (name[n]) { if (name[n] == '.') dot = n; n++; }
    int stem_len = dot > 0 ? dot : n;
    int k = 0;
    for (; k < stem_len && k < 7; k++) stem[k] = name[k];
    if (stem_len > 7) stem[6] = '~';
    stem[k] = 0;
    int e = 0;
    if (dot > 0) for (int j = dot; name[j] && e < 4; j++) ext[e++] = name[j];
    ext[e] = 0;
}

void draw_desktop_file_icons(void) {
    int kind, slot;
    for (int n = 0; desk_item(n, &kind, &slot); n++) {
        int x = desk_item_x(n), y = desk_item_y(n);
        char stem[8], ext[5];
        desk_label(kind == DESK_KIND_DOC ? fs_doc_name(slot) : desktop_prog_name[slot], stem, ext);
        const u32 *own = kind == DESK_KIND_PROG ? mwp_icon32_of(slot) : 0;           /* a program may carry its own icon (tools/mwp_pack.py) */
        if (own) blit_rgba32(x + (ICON_SLOT_W - ICON_GLYPH_W) / 2, y, own);
        else blit_icon32(x + (ICON_SLOT_W - ICON_GLYPH_W) / 2, y, kind == DESK_KIND_DOC ? ICONC_DOC : ICONC_PROG);
        int n1 = 0, n2 = 0; while (stem[n1]) n1++; while (ext[n2]) n2++;
        font_draw_k(x + (ICON_SLOT_W - font_width_k(stem)) / 2, y + ICON_GLYPH_H + 4, stem, desktop_fg);
        if (n2) font_draw_k(x + (ICON_SLOT_W - font_width_k(ext)) / 2, y + ICON_GLYPH_H + 4 + FONT_CELL + 1, ext, desktop_fg);
    }
}

