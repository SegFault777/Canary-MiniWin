/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_WEB_AUTOTEST_H
#define MW_APPS_WEB_AUTOTEST_H

/* apps/web/autotest.h -- the -DMW_AUTOTEST_URL test hook (compiled out of normal builds; the code is in autotest.c). */
#ifdef MW_AUTOTEST_URL
void mw_autotest_step(void);        /* called once per kmain() pass */
#endif

#endif
