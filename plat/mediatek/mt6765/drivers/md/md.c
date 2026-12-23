/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * The cellular modem's power domain.
 *
 * The preloader powers the modem up for a later stage to load its firmware.
 * Left like that, a modem that runs no firmware still asserts its reset-value
 * requests to the SPM for the 26 MHz crystal, the infra bus and the DRAM, and
 * system suspend never gets further than turning the CPUs off.
 *
 * No stage of this boot chain loads a modem firmware, so BL31 powers the modem
 * down at boot. An OS that wants to run one owns the power domain from there:
 * the registers used here are open to the normal world.
 */

#include <stdbool.h>

#include <common/debug.h>
#include <drivers/delay_timer.h>
#include <lib/mmio.h>
#include <lib/utils_def.h>

#include <md.h>
#include <platform_def.h>

/* Clock gates of the modem's two inputs from the clock generator */
#define CLK_MODE			(TOPCKGEN_BASE + U(0x000))
#define CLK_MODE_MD_GATES		(BIT_32(8) | BIT_32(9))

/* Which modem clock requests reach the SPM */
#define INFRA_MD_SRCCLKENA		(INFRACFG_AO_BASE + U(0xf0c))
#define INFRA_MD_SRCCLKENA_MASK		U(0xff)

/* Protection of the buses between the infra and the other power domains */
#define INFRA_BUS_PROT_STA		(INFRACFG_AO_BASE + U(0x228))
#define INFRA_BUS_PROT_1_STA		(INFRACFG_AO_BASE + U(0x258))
#define INFRA_BUS_PROT_SET		(INFRACFG_AO_BASE + U(0x2a0))
#define INFRA_BUS_PROT_CLR		(INFRACFG_AO_BASE + U(0x2a4))
#define INFRA_BUS_PROT_1_SET		(INFRACFG_AO_BASE + U(0x2a8))
#define INFRA_BUS_PROT_1_CLR		(INFRACFG_AO_BASE + U(0x2ac))

#define SPM_PWR_STATUS			(SPM_BASE + U(0x180))
#define SPM_PWR_STATUS_2ND		(SPM_BASE + U(0x184))
#define PWR_STATUS_MD			BIT_32(0)

#define SPM_MD_PWR_CON			(SPM_BASE + U(0x320))
#define MD_PWR_RST_B			BIT_32(0)
#define MD_PWR_ISO			BIT_32(1)
#define MD_PWR_ON			BIT_32(2)
#define MD_PWR_ON_2ND			BIT_32(3)
#define MD_PWR_CLK_DIS			BIT_32(4)
#define MD_PWR_SRAM_PDN			BIT_32(8)

/* The modem's SRAM isolation is on when this bit is clear */
#define SPM_MD_SRAM_ISO_CON		(SPM_BASE + U(0x394))
#define MD_SRAM_ISO_B			BIT_32(0)

#define SPM_MD_EXTRA_PWR_CON		(SPM_BASE + U(0x398))
#define MD_EXTRA_PWR_OFF		BIT_32(0)

#define MD_TIMEOUT_US			U(1000)

/* In this order: each step stops the masters that the next one relies on */
static const struct {
	uintptr_t set;
	uintptr_t clr;
	uintptr_t sta;
	uint32_t mask;
} md_bus_prot[] = {
	{ INFRA_BUS_PROT_SET, INFRA_BUS_PROT_CLR, INFRA_BUS_PROT_STA,
	  BIT_32(7) },
	{ INFRA_BUS_PROT_SET, INFRA_BUS_PROT_CLR, INFRA_BUS_PROT_STA,
	  BIT_32(3) | BIT_32(4) },
	{ INFRA_BUS_PROT_1_SET, INFRA_BUS_PROT_1_CLR, INFRA_BUS_PROT_1_STA,
	  BIT_32(6) },
};

static bool md_wait(uintptr_t reg, uint32_t mask, uint32_t val)
{
	uint64_t timeout = timeout_init_us(MD_TIMEOUT_US);

	while ((mmio_read_32(reg) & mask) != val) {
		if (timeout_elapsed(timeout)) {
			return false;
		}
	}

	return true;
}

/* Cut the modem off from the buses, or leave them all as they were */
static bool md_bus_protect(void)
{
	unsigned int i;

	for (i = 0U; i < ARRAY_SIZE(md_bus_prot); i++) {
		mmio_write_32(md_bus_prot[i].set, md_bus_prot[i].mask);
		if (!md_wait(md_bus_prot[i].sta, md_bus_prot[i].mask,
			     md_bus_prot[i].mask)) {
			break;
		}
	}

	if (i == ARRAY_SIZE(md_bus_prot)) {
		return true;
	}

	do {
		mmio_write_32(md_bus_prot[i].clr, md_bus_prot[i].mask);
	} while (i-- != 0U);

	return false;
}

/* Runs once, on the boot CPU, after the SPM registers are open to writes */
void md_power_off(void)
{
	/* Also off on the parts without a modem, where it is fused */
	if (((mmio_read_32(SPM_PWR_STATUS) |
	      mmio_read_32(SPM_PWR_STATUS_2ND)) & PWR_STATUS_MD) == 0U) {
		return;
	}

	if (!md_bus_protect()) {
		ERROR("MD: bus protection timed out, modem left on\n");
		return;
	}

	mmio_setbits_32(SPM_MD_EXTRA_PWR_CON, MD_EXTRA_PWR_OFF);
	mmio_setbits_32(SPM_MD_PWR_CON, MD_PWR_CLK_DIS);
	mmio_setbits_32(SPM_MD_PWR_CON, MD_PWR_ISO);
	mmio_clrbits_32(SPM_MD_SRAM_ISO_CON, MD_SRAM_ISO_B);
	mmio_setbits_32(SPM_MD_PWR_CON, MD_PWR_SRAM_PDN);
	mmio_clrbits_32(SPM_MD_PWR_CON, MD_PWR_ON);
	mmio_clrbits_32(SPM_MD_PWR_CON, MD_PWR_ON_2ND);

	/* Isolated by now: a late switch does no harm */
	if (!md_wait(SPM_PWR_STATUS, PWR_STATUS_MD, 0U) ||
	    !md_wait(SPM_PWR_STATUS_2ND, PWR_STATUS_MD, 0U)) {
		WARN("MD: power switches still on\n");
	}

	mmio_clrbits_32(SPM_MD_PWR_CON, MD_PWR_RST_B);

	mmio_setbits_32(CLK_MODE, CLK_MODE_MD_GATES);
	mmio_clrbits_32(INFRA_MD_SRCCLKENA, INFRA_MD_SRCCLKENA_MASK);
}
