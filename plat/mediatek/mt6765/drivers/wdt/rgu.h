/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef RGU_H
#define RGU_H

#include <lib/utils_def.h>
#include <platform_def.h>

#define RGU_WDT_MODE			(RGU_BASE + U(0x00))
#define RGU_WDT_STATUS			(RGU_BASE + U(0x0c))
#define RGU_WDT_RESTART			(RGU_BASE + U(0x08))
#define RGU_WDT_SWRST			(RGU_BASE + U(0x14))
#define RGU_WDT_NONRST_REG		(RGU_BASE + U(0x20))
#define RGU_WDT_NONRST_REG2		(RGU_BASE + U(0x24))
#define RGU_WDT_REQ_MODE		(RGU_BASE + U(0x30))
#define RGU_WDT_LATCH_CTL		(RGU_BASE + U(0x44))
#define RGU_WDT_SYSDBG_DEG_EN1		(RGU_BASE + U(0x88))
#define RGU_WDT_SYSDBG_DEG_EN2		(RGU_BASE + U(0x8c))
#define RGU_WDT_DEBUG_CTL2		(RGU_BASE + U(0xa0))

#define RGU_WDT_MODE_KEY		U(0x22000000)
#define RGU_WDT_MODE_KEY_MASK		U(0xff000000)
#define RGU_WDT_MODE_ENABLE		BIT_32(0)
#define RGU_WDT_MODE_EXTEN		BIT_32(2)
#define RGU_WDT_MODE_IRQ		BIT_32(3)
#define RGU_WDT_MODE_AUTO_RESTART	BIT_32(4)
#define RGU_WDT_MODE_DUAL_MODE		BIT_32(6)
#define RGU_WDT_MODE_DDR_RESERVE	BIT_32(7)

#define RGU_WDT_RESTART_KEY		U(0x1971)
#define RGU_WDT_SWRST_KEY		U(0x1209)

#define RGU_WDT_REQ_MODE_KEY		U(0x33000000)
#define RGU_WDT_REQ_MODE_SYSRST		BIT_32(3)

#define RGU_WDT_LATCH_CTL_KEY		U(0x95000000)
#define RGU_WDT_LATCH_CTL_DVFSRC	BIT_32(13)

#define RGU_WDT_DEBUG_CTL2_KEY		U(0x55000000)
#define RGU_WDT_DEBUG_CTL2_DVFSRC_EN	BIT_32(9)

#define RGU_WDT_KEY_MASK		U(0xff000000)

#define RGU_WDT_REBOOT_MODE_MASK	U(0xf)
#define RGU_WDT_BYPASS_PWR_KEY		BIT_32(13)
#define RGU_WDT_SUSPEND_DIS		BIT_32(14)

void rgu_wdt_kick(void);
void rgu_disable_sysrst_request(void);
void rgu_suspend_notify(void);
void rgu_resume_notify(void);
void rgu_enable_dvfsrc(void);
void __dead2 rgu_sw_reset(void);

#endif /* RGU_H */
