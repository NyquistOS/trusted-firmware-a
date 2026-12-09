/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <lib/mmio.h>

#include <mcucfg.h>
#include <plat_private.h>
#include <platform_def.h>

#define SYSTIMER_CNTCR		(SYSTIMER_BASE + U(0x0))
#define SYSTIMER_COMP_15_EN	BIT_32(10)

static uint32_t cpuxgpt_read(uint32_t idx)
{
	mmio_write_32(MCUCFG_CPUXGPT_INDEX, idx);
	return mmio_read_32(MCUCFG_CPUXGPT_CTL);
}

static void cpuxgpt_write(uint32_t idx, uint32_t val)
{
	mmio_write_32(MCUCFG_CPUXGPT_INDEX, idx);
	mmio_write_32(MCUCFG_CPUXGPT_CTL, val);
}

/*
 * The generic timers of both clusters count the CPUXGPT, which runs from the
 * 26 MHz system clock. Divide it by two (SYS_COUNTER_FREQ_IN_TICKS, 13 MHz),
 * start it, and enable the systimer drift compensation.
 */
void mt_timer_init(void)
{
	uint32_t ctl = cpuxgpt_read(CPUXGPT_IDX_CTL);

	ctl &= ~CPUXGPT_CTL_CLK_DIV_MASK;
	ctl |= CPUXGPT_CTL_CLK_DIV2;
	cpuxgpt_write(CPUXGPT_IDX_CTL, ctl);
	cpuxgpt_write(CPUXGPT_IDX_CTL, ctl | CPUXGPT_CTL_EN);

	mmio_setbits_32(SYSTIMER_CNTCR, SYSTIMER_COMP_15_EN);
}
