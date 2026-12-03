/* SPDX-License-Identifier: GPL-3.0-only */
/* icon16.c -- the definitions of ui/icon16.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "ui/icon16.h"
#include "apps/progwin.h"
#include "fs/mwfs/fs.h"
#include "kernel/types.h"
#include "mm/heap/mm.h"

/* The catalog names (tools/install_icons.py upper-cases the 16x16 file stem). IC_UP is the pack's "Open2" (the green arrow that
 * leaves a folder). Since the second bundle the folders are: IC_FOLDER = "Closed_Folder" (what a folder looks like in a list or in the
 * tree) and IC_FOLDER_OPEN = "Folder" (the same folder with its lid up: the one that is open / selected). */
static const char *const ic16_names[IC16_COUNT] = {
    "DOC", "PROGRAM", "CLOSED_FOLDER", "FOLDER", "PC", "DRIVE", "IDE_DRIVE", "SATA_DRIVE", "NVME_DRIVE", "SCSI_DRIVE", "USB_2_0", "FD_144", "CD-ROM",
    "HTML_CODE", "CSS_CODE", "JAVASCRIPT_CODE", "C_CODE", "ASM_CODE", "NOTEPAD", "SETTING", "WEB", "TERMINAL", "FILEMANAGER", "WARNING", "ERROR", "HELP",
    "POWER", "REFRESH", "TRASHCAN", "SEARCH", "SECURITY", "EARTH", "UNKNOWN_DRIVE", "NEXT", "OPEN2",
    "COPY", "CUT", "PASTE", "PREV", "RESTART", "MINIWIN", "DOWNLOAD_AND_INSTALL"
};

static u32 (*ic16_cache)[16 * 16] = 0;      /* heap, allocated by the first ic16_ready() */

static u8 ic16_state[IC16_COUNT];          /* 0 = not tried yet, 1 = loaded, 2 = not in the catalog */

/* Makes sure icon `idx` is in the cache. 1 = it can be drawn, 0 = no such icon. */
int ic16_ready(int idx) {
    if (idx >= IC_CUSTOM_BASE) return ic16_custom_ptr(idx) != 0;
    if (idx < 0 || idx >= IC16_COUNT) return 0;
    if (!ic16_cache) { ic16_cache = (u32 (*)[16 * 16])kzalloc(IC16_CACHE_SLOTS * 1024); if (!ic16_cache) return 0; }
    if (ic16_state[idx]) return ic16_state[idx] == 1;
    ic16_state[idx] = 2;
    int slot = icon_find_by_name(ic16_names[idx]);
    u8 raw[ICON_16_BYTES];
    if (slot < 0 || !icon_load_slot(slot, 0, raw)) return 0;
    for (int k = 0; k < 16 * 16; k++) {
        u32 r = raw[k * 4], g = raw[k * 4 + 1], b = raw[k * 4 + 2], a = raw[k * 4 + 3];
        ic16_cache[idx][k] = (a << 24) | (r << 16) | (g << 8) | b;
    }
    ic16_state[idx] = 1;
    return 1;
}

/* The icon at its real size, top-left at (x,y). */
void ic16_blit(int x, int y, int idx) {
    if (!ic16_ready(idx)) return;
    const u32 *src = idx >= IC_CUSTOM_BASE ? ic16_custom_ptr(idx) : ic16_cache[idx];
    for (int j = 0; j < 16; j++)
        for (int i = 0; i < 16; i++) { u32 p = src[j * 16 + i]; ic16_plot(x + i, y + j, p, p >> 24); }
}

/* The icon shrunk to 12x12 (bilinear on alpha-weighted colour, so a transparent edge does not turn into a dark fringe).
 * Destination pixel i samples source coordinate (2i+1)*16/24 - 1/2, kept in 8.8 fixed point; the four neighbours get weights
 * that add up to ~256 (w>>8), each scaled by that pixel's alpha. Everything stays below 2^32: 256 x 255 x 255 = 16.6M. */
void ic16_blit12(int x, int y, int idx) {
    if (!ic16_ready(idx)) return;
    const u32 *src = idx >= IC_CUSTOM_BASE ? ic16_custom_ptr(idx) : ic16_cache[idx];
    for (int j = 0; j < 12; j++) {
        int sy = (int)(((2 * j + 1) * 2048) / 12) - 128; if (sy < 0) sy = 0;
        int y0 = sy >> 8, fy = sy & 255, y1 = y0 + 1 > 15 ? 15 : y0 + 1;
        for (int i = 0; i < 12; i++) {
            int sx = (int)(((2 * i + 1) * 2048) / 12) - 128; if (sx < 0) sx = 0;
            int x0 = sx >> 8, fx = sx & 255, x1 = x0 + 1 > 15 ? 15 : x0 + 1;
            u32 w[4] = { (u32)((256 - fx) * (256 - fy)) >> 8, (u32)(fx * (256 - fy)) >> 8, (u32)((256 - fx) * fy) >> 8, (u32)(fx * fy) >> 8 };
            u32 p[4] = { src[y0 * 16 + x0], src[y0 * 16 + x1], src[y1 * 16 + x0], src[y1 * 16 + x1] };
            u32 wsum = 0, den = 0, sr = 0, sg = 0, sb = 0;
            for (int k = 0; k < 4; k++) {
                u32 wa = w[k] * (p[k] >> 24);                  /* weight x alpha */
                wsum += w[k]; den += wa;
                sr += wa * ((p[k] >> 16) & 0xFF); sg += wa * ((p[k] >> 8) & 0xFF); sb += wa * (p[k] & 0xFF);
            }
            if (den == 0 || wsum == 0) continue;               /* fully transparent here */
            u32 a = den / wsum;                                /* 0..255 */
            u32 rr = sr / den, gg = sg / den, bb = sb / den;
            ic16_plot(x + i, y + j, (rr << 16) | (gg << 8) | bb, a);
        }
    }
}

