/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * System suspend.
 *
 * Once the last CPU waits in WFI, the firmware removes the power of the CPUs
 * and of MCUSYS. As long as no other master asks for them, it also stops the
 * DRAM, in self-refresh, the infra, and the 26 MHz clock, and lowers the core
 * voltage. A wake-up source brings everything back, and the CPU leaves reset
 * at BL31's warm entry point.
 *
 * Only CONNSYS, which Wi-Fi may keep awake, the SSPM and the external clock
 * request pin can ask for them. The modem is off (md_power_off()), and nothing
 * starts the SCP.
 *
 * How deep the last suspend got can be read from the SPM: SPM_SLEEP_TIME and
 * SPM_SW_26M_OFF_TIME count the time asleep and the time without the 26 MHz
 * clock, and SPM_SW_DEBUG records the steps that the firmware went through.
 *
 * This runs on the last CPU, with its data cache off: it takes no lock.
 */

#include <stdint.h>

#include <common/debug.h>
#include <lib/mmio.h>
#include <plat/common/platform.h>

#include <mtspmc.h>
#include <rgu.h>
#include <spm.h>
#include <spm_reg.h>
#include <spm_suspend.h>
#include <sspm.h>

/* 3 ms for the crystal to settle */
#define CLK_SETTLE_CYCLES		U(99)
#define CONN_ACK_WAIT_CYCLES		U(30)

static const struct spm_scenario suspend_scenario = {
	.flags = FLAG_SUSPEND | FLAG_DIS_ATF_ABORT,
	.flags1 = FLAG1_DIS_MCDSR,
	.standby = STANDBY_WFI_ALL_CPUS | STANDBY_SSPM_MASK_B |
		   STANDBY_SRCCLKENI_MASK_B | STANDBY_CONN_MASK_B |
		   STANDBY_CONN_DDR_EN_DBC_EN | STANDBY_CONN_SRCCLKENA_SEL(1U),
	.src_mask = SRC_CSYSPWREQ_MASK | SRC_CONN_APSRC_INFRA_MASK_B |
		    SRC_CONN_INFRA_MASK_B,
	.src2_mask = DDREN_CONN_MASK_B | DDREN_SSPM_MASK_B,
	.src3_mask = DDREN_CONN_MASK_B | DDREN_SSPM_MASK_B,
	.wake_sources = WAKE_PCM_TIMER | WAKE_SSPM_WDT | WAKE_KEYPAD |
			WAKE_AP_WDT | WAKE_CONN | WAKE_EINT | WAKE_CONN_WDT |
			WAKE_SSPM | WAKE_USB_CDSC | WAKE_USB_POWERDWN |
			WAKE_SYS_TIMER | WAKE_EINT_SECURE | WAKE_SEJ_WDT_GPT,
	.all_cpus_in_wfi = true,
};

/*
 * The PCM's watchdog stands in for the system's, which would count on during
 * the sleep: wake the system up at its first stage, then reset it. The PCM's
 * resets a system that does not come back from its longest sleep.
 */
static void watchdog_to_pcm(void)
{
	uint32_t con1 = mmio_read_32(PCM_CON1) & ~PCM_WDT_WAKE_MODE;

	mmio_write_32(PCM_TIMER_VAL, PCM_TIMER_MAX);
	mmio_write_32(PCM_WDT_VAL, PCM_TIMER_MAX + PCM_WDT_MARGIN);
	mmio_write_32(PCM_CON1, SPM_KEY | con1 | PCM_TIMER_EN | PCM_WDT_EN);

	rgu_suspend_notify();
}

static void watchdog_from_pcm(void)
{
	rgu_resume_notify();
	mmio_clrsetbits_32(PCM_CON1, PCM_WDT_EN, SPM_KEY);
}

/* Have the PCM suspend the system once this CPU, the last one, is in WFI */
void spm_suspend(void)
{
	/* An SSPM that does not answer does not keep the system awake */
	(void)sspm_spm_command(SSPM_SPM_SUSPEND);

	spmc_set_resume_cpu(plat_my_core_pos());

	mmio_write_32(SPM_CLK_SETTLE, CLK_SETTLE_CYCLES);
	mmio_write_32(SPM_CONN_ACK_WAIT, CONN_ACK_WAIT(CONN_ACK_WAIT_CYCLES));
	watchdog_to_pcm();

	mmio_write_32(SPM_SW_26M_OFF_TIME, 0U);
	mmio_write_32(SPM_SW_26M_OFF_TIME_1, 0U);

	spm_enter_scenario(&suspend_scenario, spm_vcore_dvfs_flags());
}

void spm_suspend_finish(void)
{
	uint32_t assertion = mmio_read_32(PCM_REG_DATA_INI);

	mmio_write_32(SPM_CPU_WAKEUP_EVENT, 0U);
	mmio_write_32(SPM_WAKEUP_EVENT_MASK, UINT32_MAX);
	mmio_write_32(SPM_IRQ_STA, SPM_IRQ_PCM_RETURN);
	mmio_write_32(SPM_SWINT_CLR, SPM_SWINT_ALL);
	mmio_write_32(SPM_CONN_ACK_WAIT, CONN_ACK_WAIT_OFF);

	watchdog_from_pcm();
	(void)sspm_spm_command(SSPM_SPM_RESUME);

	if (assertion != 0U) {
		ERROR("SPM: the firmware stopped at %u in suspend, requests 0x%x, steps 0x%x\n",
		      assertion, mmio_read_32(PCM_REG13_DATA),
		      mmio_read_32(SPM_SW_DEBUG));
	}

	INFO("SPM: woken by 0x%x after %u ticks, %u without 26 MHz, steps 0x%x\n",
	     mmio_read_32(SPM_SW_WAKEUP_STA), mmio_read_32(SPM_SLEEP_TIME),
	     mmio_read_32(SPM_SW_26M_OFF_TIME), mmio_read_32(SPM_SW_DEBUG));
}
