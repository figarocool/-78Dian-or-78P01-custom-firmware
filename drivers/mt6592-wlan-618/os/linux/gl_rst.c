// SPDX-License-Identifier: GPL-2.0
/*
 * gl_rst.c - Whole-Chip Reset handler ported to Linux 6.18.37 for MT6592 wlan_mt
 */
#include <linux/kernel.h>
#include <linux/workqueue.h>
#include "gl_os.h"
#include "gl_rst.h"

BOOLEAN fgIsResetting = FALSE;

VOID glResetInit(VOID)
{
	fgIsResetting = FALSE;
}

VOID glResetUninit(VOID)
{
	fgIsResetting = FALSE;
}

VOID glSendResetRequest(VOID)
{
	pr_warn("mt6592-wlan: whole-chip reset requested\n");
}

BOOLEAN kalIsResetting(VOID)
{
	return fgIsResetting;
}
