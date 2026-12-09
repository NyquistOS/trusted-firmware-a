/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <arch_helpers.h>
#include <common/debug.h>

#include <pmic.h>
#include <pmic_wrap_init.h>

static void pwrap_clrbits(uint32_t adr, uint32_t mask)
{
	uint32_t val;

	if (pwrap_read(adr, &val) == 0) {
		(void)pwrap_write(adr, val & ~mask);
	}
}

/*
 * Turn off the MT6357 "smart reset" (long power key press) logic, as the
 * stock firmware does before a software reset or a power off.
 */
void mt6357_disable_smart_reset(void)
{
	pwrap_clrbits(MT6357_SMART_RST_ADDR,
		      MT6357_RG_SMART_RST_MODE | MT6357_RG_SMART_RST_SDN_EN);
}

void __dead2 mt6357_power_off(void)
{
	/* Enable the shutdown delay so the rails ramp down in sequence */
	(void)pwrap_write(MT6357_TMA_KEY_ADDR, MT6357_TMA_KEY);
	pwrap_clrbits(MT6357_SDN_DLY_ADDR, MT6357_RG_SDN_DLY_ENB);
	(void)pwrap_write(MT6357_TMA_KEY_ADDR, 0U);

	mt6357_disable_smart_reset();

	/* Release the power hold: the PMIC cuts all rails */
	pwrap_clrbits(MT6357_PWRHOLD_ADDR, MT6357_RG_PWRHOLD);

	for (;;) {
		wfi();
	}
}
