/* SPDX-License-Identifier: GPL-3.0-only */
/* No USB drives: the stand-in for drivers/bus/usb/msc.c in the host tests that link drivers/storage/blk.c (it calls msc_read/msc_write for the usb
 * range of the disk table) but have nothing to do with USB. host_msc_test.c tests the real msc.c. */
#ifndef HOST_MSC_STUB_H
#define HOST_MSC_STUB_H
#include "../../src/drivers/bus/usb/msc.h"
msc_dev_t msc_devs[MSC_MAX_DEVS];
int msc_read(int idx, u32 lba, void *buf)        { (void)idx; (void)lba; (void)buf; return 0; }
int msc_write(int idx, u32 lba, const void *buf) { (void)idx; (void)lba; (void)buf; return 0; }
#endif
