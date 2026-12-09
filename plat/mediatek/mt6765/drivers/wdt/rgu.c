/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <arch_helpers.h>
#include <drivers/delay_timer.h>
#include <lib/mmio.h>

#include <pmic_wrap_init.h>
#include <rgu.h>

void rgu_wdt_kick(void)
{
	mmio_write_32(RGU_WDT_RESTART, RGU_WDT_RESTART_KEY);
}

/* Do not let the SYSRST pin turn into a watchdog reset request */
void rgu_disable_sysrst_request(void)
{
	uint32_t mode = mmio_read_32(RGU_WDT_REQ_MODE);

	mmio_write_32(RGU_WDT_SYSDBG_DEG_EN1, 0U);
	mmio_write_32(RGU_WDT_SYSDBG_DEG_EN2, 0U);
	mmio_write_32(RGU_WDT_REQ_MODE, (mode & ~RGU_WDT_REQ_MODE_SYSRST) |
		      RGU_WDT_REQ_MODE_KEY);
}

void __dead2 rgu_sw_reset(void)
{
	uint32_t mode;

	rgu_wdt_kick();

	/*
	 * A plain reboot (no reboot mode recorded by the normal world) must
	 * not wait for the power key in the preloader.
	 */
	if ((mmio_read_32(RGU_WDT_NONRST_REG2) &
	     RGU_WDT_REBOOT_MODE_MASK) == 0U) {
		mmio_setbits_32(RGU_WDT_NONRST_REG2, RGU_WDT_BYPASS_PWR_KEY);
	}

	/* Keep the reset cause for the next boot */
	mmio_write_32(RGU_WDT_NONRST_REG, mmio_read_32(RGU_WDT_STATUS));

	mode = mmio_read_32(RGU_WDT_MODE);
	mode &= ~(RGU_WDT_MODE_DDR_RESERVE | RGU_WDT_MODE_DUAL_MODE |
		  RGU_WDT_MODE_IRQ | RGU_WDT_MODE_AUTO_RESTART);
	mmio_write_32(RGU_WDT_MODE, mode | RGU_WDT_MODE_KEY |
		      RGU_WDT_MODE_EXTEN);

	rgu_disable_sysrst_request();

	/* Stop the PMIC wrapper so no transfer is cut in half by the reset */
	mmio_write_32(PMIC_WRAP_WRAP_EN, 0U);
	udelay(10U);

	mmio_write_32(RGU_WDT_SWRST, RGU_WDT_SWRST_KEY);

	for (;;) {
		wfi();
	}
}
