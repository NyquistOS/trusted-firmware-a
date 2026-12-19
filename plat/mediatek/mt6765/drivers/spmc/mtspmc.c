/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <assert.h>

#include <drivers/delay_timer.h>
#include <lib/mmio.h>

#include <mcucfg.h>
#include <mtspmc.h>
#include "mtspmc_private.h"
#include <platform_def.h>

struct spmc_cluster_regs {
	uintptr_t cluster_pwr_con;
	uintptr_t cpu0_pwr_con;
	uintptr_t cpu0_spmc_ctl;
	uintptr_t cluster_spmc;
	uintptr_t bootaddr;
	uintptr_t archstate;
	uint32_t cluster_status;
	uint32_t cpu0_status_shift;
	uint32_t prot_mask;
};

static const struct spmc_cluster_regs spmc_regs[PLATFORM_CLUSTER_COUNT] = {
	{
		.cluster_pwr_con = SPM_MP0_CPUTOP_PWR_CON,
		.cpu0_pwr_con = SPM_MP0_CPU0_PWR_CON,
		.cpu0_spmc_ctl = MCUCFG_MP0_CPU0_SPMC_CTL,
		.cluster_spmc = MCUCFG_MP0_SPMC,
		.bootaddr = MCUCFG_MP0_MISC_CONFIG2,
		.archstate = MCUCFG_MP0_MISC_CONFIG3,
		.cluster_status = PWR_STATUS_MP0_CPUTOP,
		.cpu0_status_shift = PWR_STATUS_MP0_CPU0_SHIFT,
		.prot_mask = MP0_CPUTOP_PROT_MASK,
	},
	{
		.cluster_pwr_con = SPM_MP1_CPUTOP_PWR_CON,
		.cpu0_pwr_con = SPM_MP1_CPU0_PWR_CON,
		.cpu0_spmc_ctl = MCUCFG_MP1_CPU0_SPMC_CTL,
		.cluster_spmc = MCUCFG_MP1_SPMC,
		.bootaddr = MCUCFG_MP1_MISC_CONFIG2,
		.archstate = MCUCFG_MP1_MISC_CONFIG3,
		.cluster_status = PWR_STATUS_MP1_CPUTOP,
		.cpu0_status_shift = PWR_STATUS_MP1_CPU0_SHIFT,
		.prot_mask = MP1_CPUTOP_PROT_MASK,
	},
};

static uintptr_t cpu_pwr_con(unsigned int cluster, unsigned int cpu)
{
	return spmc_regs[cluster].cpu0_pwr_con + (cpu * 4U);
}

static uintptr_t cpu_spmc_ctl(unsigned int cluster, unsigned int cpu)
{
	return spmc_regs[cluster].cpu0_spmc_ctl + (cpu * 4U);
}

/*
 * Hand CPU power control over to the hardware SPMC sequencers. Must run once
 * at cold boot, before any secondary CPU is powered on.
 */
void spmc_init(void)
{
	unsigned int cluster, cpu;

	/* Clear the MCUSYS "all on" mux, as the stock firmware does first */
	mmio_clrbits_32(MCUCFG_MCU_ALL_PWR_ON_CTRL, BIT_32(2));
	mmio_clrbits_32(MCUCFG_MCU_ALL_PWR_ON_CTRL, BIT_32(1));

	mmio_write_32(SPM_POWERON_CONFIG_EN,
		      SPM_PROJECT_CODE | SPM_MD_BCLK_CG_EN | SPM_BCLK_CG_EN);

	/* 0: SPMC mode, 1: legacy mode */
	mmio_write_32(SPM_BYPASS_SPMC, 0U);

	mmio_clrbits_32(spmc_regs[0].cluster_pwr_con, PWRCTRL_PWR_ON_2ND);
	mmio_clrbits_32(spmc_regs[1].cluster_pwr_con, PWRCTRL_PWR_ON_2ND);
	mmio_setbits_32(spmc_regs[1].cluster_pwr_con, PWRCTRL_PWR_RST_B);
	mmio_clrbits_32(spmc_regs[1].cluster_pwr_con, PWRCTRL_PWR_CLK_DIS);

	for (cluster = 0U; cluster < PLATFORM_CLUSTER_COUNT; cluster++) {
		for (cpu = 0U; cpu < PLATFORM_MAX_CPUS_PER_CLUSTER; cpu++) {
			mmio_clrbits_32(cpu_pwr_con(cluster, cpu),
					PWRCTRL_PWR_ON_2ND);
		}
	}

	for (cluster = 0U; cluster < PLATFORM_CLUSTER_COUNT; cluster++) {
		for (cpu = 0U; cpu < PLATFORM_MAX_CPUS_PER_CLUSTER; cpu++) {
			/* CPU0 of cluster 0 is the one running this code */
			if ((cluster == 0U) && (cpu == 0U)) {
				continue;
			}
			mmio_setbits_32(cpu_pwr_con(cluster, cpu),
					PWRCTRL_PWR_RST_B);
		}

		/*
		 * A CPU is powered down by another one once it is in WFI,
		 * as by MediaTek's firmware: the SPMC would otherwise wait
		 * for a Q-channel handshake that the CPUs never complete.
		 */
		for (cpu = 0U; cpu < PLATFORM_MAX_CPUS_PER_CLUSTER; cpu++) {
			mmio_setbits_32(cpu_spmc_ctl(cluster, cpu),
					SPMC_SW_NO_WAIT_Q);
		}

		/*
		 * Clusters are powered down by another CPU too: keep the SPMC
		 * from switching a cluster off on its own when its last CPU
		 * stops.
		 */
		mmio_setbits_32(spmc_regs[cluster].cluster_spmc,
				SPMC_SW_COQ_DIS | SPMC_SW_NO_WAIT_Q);
	}
}

bool spm_get_cluster_powerstate(unsigned int cluster)
{
	assert(cluster < PLATFORM_CLUSTER_COUNT);

	return (mmio_read_32(SPM_PWR_STATUS) &
		spmc_regs[cluster].cluster_status) != 0U;
}

bool spm_get_cpu_powerstate(unsigned int cluster, unsigned int cpu)
{
	assert(cluster < PLATFORM_CLUSTER_COUNT);
	assert(cpu < PLATFORM_MAX_CPUS_PER_CLUSTER);

	return (mmio_read_32(SPM_PWR_STATUS) &
		BIT_32(spmc_regs[cluster].cpu0_status_shift + cpu)) != 0U;
}

void spm_poweron_cluster(unsigned int cluster)
{
	assert(cluster < PLATFORM_CLUSTER_COUNT);

	mmio_setbits_32(spmc_regs[cluster].cluster_pwr_con, PWRCTRL_PWR_ON);
	while (!spm_get_cluster_powerstate(cluster)) {
	}

	/* Release the bus protection between the cluster and the infra */
	mmio_write_32(INFRA_TOPAXI_PROTECTEN_1_CLR, spmc_regs[cluster].prot_mask);
}

/*
 * Power down a cluster whose CPUs are all powered down, from a CPU of another
 * cluster: block the bus between the cluster and the infra, then remove the
 * cluster power. Returns false if either step times out, with the cluster
 * left powered and its bus unblocked.
 */
bool spm_poweroff_cluster(unsigned int cluster, unsigned int timeout_us)
{
	const uint32_t mask = spmc_regs[cluster].prot_mask;
	uint64_t timeout;

	assert(cluster < PLATFORM_CLUSTER_COUNT);

	/* Cut the power right away instead of waiting for the cluster */
	mmio_setbits_32(spmc_regs[cluster].cluster_spmc,
			SPMC_SW_COQ_DIS | SPMC_SW_NO_WAIT_Q);

	mmio_write_32(INFRA_TOPAXI_PROTECTEN_1_SET, mask);
	timeout = timeout_init_us(timeout_us);
	while ((mmio_read_32(INFRA_TOPAXI_PROTECTEN_STA1_1) & mask) != mask) {
		if (timeout_elapsed(timeout)) {
			mmio_write_32(INFRA_TOPAXI_PROTECTEN_1_CLR, mask);
			return false;
		}
	}

	mmio_clrbits_32(spmc_regs[cluster].cluster_pwr_con, PWRCTRL_PWR_ON);
	timeout = timeout_init_us(timeout_us);
	while (spm_get_cluster_powerstate(cluster)) {
		if (timeout_elapsed(timeout)) {
			spm_poweron_cluster(cluster);
			return false;
		}
	}

	return true;
}

void spm_poweron_cpu(unsigned int cluster, unsigned int cpu)
{
	uintptr_t pwr_con = cpu_pwr_con(cluster, cpu);

	mmio_setbits_32(pwr_con, PWRCTRL_PWR_RST_B);
	mmio_setbits_32(pwr_con, PWRCTRL_PWR_ON);
	while (!spm_get_cpu_powerstate(cluster, cpu)) {
	}
}

bool spm_get_cpu_standbywfi(unsigned int cluster, unsigned int cpu)
{
	assert(cluster < PLATFORM_CLUSTER_COUNT);
	assert(cpu < PLATFORM_MAX_CPUS_PER_CLUSTER);

	return (mmio_read_32(SPM_CPU_IDLE_STA) &
		BIT_32(CPU_IDLE_STA_STANDBYWFI_SHIFT +
		       (cluster * PLATFORM_MAX_CPUS_PER_CLUSTER) + cpu)) != 0U;
}

/*
 * Power down a CPU from another CPU, once it waits in WFI with its caches
 * and coherency off. The SPMC does not wait for the CPU (SPMC_SW_NO_WAIT_Q,
 * see spmc_init()): it removes the power as soon as PWR_ON is cleared.
 * Returns false, with the CPU left powered, if the CPU does not reach WFI or
 * the power does not go within the timeout.
 */
bool spm_poweroff_cpu(unsigned int cluster, unsigned int cpu,
		      unsigned int timeout_us)
{
	uintptr_t pwr_con = cpu_pwr_con(cluster, cpu);
	uint64_t timeout;

	timeout = timeout_init_us(timeout_us);
	while (!spm_get_cpu_standbywfi(cluster, cpu)) {
		if (timeout_elapsed(timeout)) {
			return false;
		}
	}

	mmio_clrbits_32(pwr_con, PWRCTRL_PWR_ON_2ND);
	mmio_clrbits_32(pwr_con, PWRCTRL_PWR_ON);

	timeout = timeout_init_us(timeout_us);
	while (spm_get_cpu_powerstate(cluster, cpu)) {
		if (timeout_elapsed(timeout)) {
			mmio_setbits_32(pwr_con, PWRCTRL_PWR_ON);
			return false;
		}
	}

	mmio_clrbits_32(pwr_con, PWRCTRL_PWR_RST_B);

	return true;
}

void mcucfg_init_archstate(unsigned int cluster, unsigned int cpu, bool arm64)
{
	uint32_t bit = BIT_32(MCUCFG_AA64NAA32_SHIFT + cpu);

	assert(cluster < PLATFORM_CLUSTER_COUNT);

	if (arm64) {
		mmio_setbits_32(spmc_regs[cluster].archstate, bit);
	} else {
		mmio_clrbits_32(spmc_regs[cluster].archstate, bit);
	}
}

void mcucfg_set_bootaddr(unsigned int cluster, unsigned int cpu,
			 uintptr_t bootaddr)
{
	assert(cluster < PLATFORM_CLUSTER_COUNT);

	mmio_write_32(spmc_regs[cluster].bootaddr +
		      (cpu << MCUCFG_BOOTADDR_STRIDE_SHIFT), (uint32_t)bootaddr);
}
