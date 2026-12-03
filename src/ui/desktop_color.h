/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_DESKTOP_COLOR_H
#define MW_UI_DESKTOP_COLOR_H
#include "kernel/types.h"

/* The desktop colours are variables since alpha-12 (Settings > Display picks a preset; the theme only supplies the first value). The
 * caption colour follows the background so the icon names stay readable on any preset. Own module since alpha-15: they used to be
 * `static` variables of main.c, which no module of its own could see. */
extern u32 desktop_bg;
extern u32 desktop_fg;
#define DESKTOP_COLOR_BG      (desktop_bg)
#define DESKTOP_COLOR_ICON_BG (desktop_bg)

#endif
