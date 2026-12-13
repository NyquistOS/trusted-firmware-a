/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <stdbool.h>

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

/*
 * Whether rgu_suspend_notify() stopped the watchdog for the suspend in
 * progress. The vendor kernel asks for it with SPM_ARGS(PCM_WDT) before it
 * suspends, and the suspend itself does it for an OS that only uses PSCI:
 * only the first request of a suspend stops the watchdog, and only the first
 * one after it restarts it.
 */
static bool rgu_suspend_stopped;

/*
 * Stop the watchdog for system suspend, recording in a register that keeps
 * its value across a watchdog reset whether it was running, as MediaTek's
 * BL31 does: the PCM watchdog takes over while the system sleeps.
 */
void rgu_suspend_notify(void)
{
	uint32_t mode;

	if (rgu_suspend_stopped) {
		return;
	}
	rgu_suspend_stopped = true;

	mode = mmio_read_32(RGU_WDT_MODE) & ~RGU_WDT_MODE_KEY_MASK;
	if ((mode & RGU_WDT_MODE_ENABLE) != 0U) {
		mmio_setbits_32(RGU_WDT_NONRST_REG2, RGU_WDT_SUSPEND_DIS);
	} else {
		mmio_clrbits_32(RGU_WDT_NONRST_REG2, RGU_WDT_SUSPEND_DIS);
	}

	mmio_write_32(RGU_WDT_MODE, (mode & ~RGU_WDT_MODE_ENABLE) |
		      RGU_WDT_MODE_KEY);
	rgu_wdt_kick();
}

/* Restart the watchdog if rgu_suspend_notify() stopped it */
void rgu_resume_notify(void)
{
	uint32_t mode;

	if (!rgu_suspend_stopped) {
		return;
	}
	rgu_suspend_stopped = false;

	if ((mmio_read_32(RGU_WDT_NONRST_REG2) & RGU_WDT_SUSPEND_DIS) == 0U) {
		return;
	}

	mmio_clrbits_32(RGU_WDT_NONRST_REG2, RGU_WDT_SUSPEND_DIS);

	mode = mmio_read_32(RGU_WDT_MODE) & ~RGU_WDT_MODE_KEY_MASK;
	mmio_write_32(RGU_WDT_MODE, mode | RGU_WDT_MODE_ENABLE |
		      RGU_WDT_MODE_KEY);
	rgu_wdt_kick();
}

/*
 * Now that the DVFSRC runs, make the watchdog pause it before a reset and
 * wait for it to acknowledge, which the preloader checks when it keeps the
 * DRAM content over the reset (DDR reserve mode), and latch its state for the
 * next boot. As in MediaTek's BL31, this is never undone.
 */
void rgu_enable_dvfsrc(void)
{
	uint32_t val;

	val = mmio_read_32(RGU_WDT_DEBUG_CTL2) & ~RGU_WDT_KEY_MASK;
	mmio_write_32(RGU_WDT_DEBUG_CTL2, val | RGU_WDT_DEBUG_CTL2_DVFSRC_EN |
		      RGU_WDT_DEBUG_CTL2_KEY);

	val = mmio_read_32(RGU_WDT_LATCH_CTL) & ~RGU_WDT_KEY_MASK;
	mmio_write_32(RGU_WDT_LATCH_CTL, val | RGU_WDT_LATCH_CTL_DVFSRC |
		      RGU_WDT_LATCH_CTL_KEY);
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
