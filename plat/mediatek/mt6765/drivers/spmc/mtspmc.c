/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * Power of the CPUs and of their clusters.
 *
 * Each CPU and each cluster has a power control in the SPM and a hardware
 * sequencer, the SPMC, in MCUSYS: software only sets or clears PWR_ON, and the
 * SPMC switches the power, clock, isolation and SRAM in the right order.
 *
 * The SPMC can also wait for a CPU to agree to lose its power, which the CPUs
 * of this SoC never do. So it is told not to wait, and one CPU removes the
 * power of another once that one is in WFI, with its caches off and out of
 * coherency. The same goes for a cluster, whose path to the infra has to be
 * blocked first.
 */

#include <assert.h>

#include <drivers/delay_timer.h>
#include <lib/mmio.h>
#include <lib/utils_def.h>

#include <mcucfg.h>
#include <mtspmc.h>
#include <platform_def.h>

/* SPM */
#define SPM_POWERON_CONFIG_EN		(SPM_BASE + U(0x000))
#define SPM_KEY				(U(0xb16) << 16)
#define SPM_BCLK_CG_EN			BIT_32(0)
#define SPM_MD_BCLK_CG_EN		BIT_32(1)

#define SPM_CPU_IDLE_STA		(SPM_BASE + U(0x174))
#define CPU_IDLE_STA_WFI(core_pos)	BIT_32(U(10) + (core_pos))

#define SPM_PWR_STATUS			(SPM_BASE + U(0x180))

#define PWR_RST_B			BIT_32(0)
#define PWR_ON				BIT_32(2)
#define PWR_ON_2ND			BIT_32(3)
#define PWR_CLK_DIS			BIT_32(4)

/* 0: the SPMCs drive the power, 1: software does */
#define SPM_BYPASS_SPMC			(SPM_BASE + U(0x2b4))

#define SPM_ROOT_CPUTOP_ADDR		(SPM_BASE + U(0x570))
#define SPM_ROOT_CORE_ADDR		(SPM_BASE + U(0x574))

/* Bus protection */
#define INFRA_PROTECT_1_STA		(INFRACFG_AO_BASE + U(0x258))
#define INFRA_PROTECT_1_SET		(INFRACFG_AO_BASE + U(0x2a8))
#define INFRA_PROTECT_1_CLR		(INFRACFG_AO_BASE + U(0x2ac))

/* A CPU turned off may still have caches to clean before its WFI */
#define WFI_TIMEOUT_US			U(10000)
#define SWITCH_TIMEOUT_US		U(1000)

static const struct {
	uintptr_t pwr_con;		/* SPM: the cluster's power control */
	uintptr_t cpu_pwr_con;		/* SPM: that of its first CPU */
	uint32_t status;		/* SPM_PWR_STATUS */
	unsigned int cpu_status_shift;
	uint32_t protect;		/* INFRA_PROTECT_1 */
	uintptr_t spmc;			/* MCUCFG: the cluster's SPMC */
	uintptr_t cpu_spmc;		/* MCUCFG: that of its first CPU */
	uintptr_t entry;		/* MCUCFG: reset vector, first CPU */
	uintptr_t aa64;			/* MCUCFG: reset to AArch64 */
} clusters[PLATFORM_CLUSTER_COUNT] = {
	{
		.pwr_con = SPM_BASE + U(0x204),
		.cpu_pwr_con = SPM_BASE + U(0x208),
		.status = BIT_32(8),
		.cpu_status_shift = 9U,
		.protect = BIT_32(10) | BIT_32(12) | BIT_32(13) | BIT_32(26),
		.spmc = MCUCFG_MP0_SPMC,
		.cpu_spmc = MCUCFG_MP0_CPU0_SPMC_CTL,
		.entry = MCUCFG_MP0_MISC_CONFIG2,
		.aa64 = MCUCFG_MP0_MISC_CONFIG3,
	},
	{
		.pwr_con = SPM_BASE + U(0x218),
		.cpu_pwr_con = SPM_BASE + U(0x21c),
		.status = BIT_32(15),
		.cpu_status_shift = 16U,
		.protect = BIT_32(11) | BIT_32(14) | BIT_32(15) | BIT_32(27),
		.spmc = MCUCFG_MP1_SPMC,
		.cpu_spmc = MCUCFG_MP1_CPU0_SPMC_CTL,
		.entry = MCUCFG_MP1_MISC_CONFIG2,
		.aa64 = MCUCFG_MP1_MISC_CONFIG3,
	},
};

static uintptr_t cpu_pwr_con(unsigned int cluster, unsigned int cpu)
{
	return clusters[cluster].cpu_pwr_con + (cpu * 4U);
}

static uint32_t cpu_status(unsigned int cluster, unsigned int cpu)
{
	return BIT_32(clusters[cluster].cpu_status_shift + cpu);
}

/* Wait until the bits of "mask" read as in "val" */
static bool wait_bits(uintptr_t reg, uint32_t mask, uint32_t val,
		      unsigned int timeout_us)
{
	const uint64_t timeout = timeout_init_us(timeout_us);

	while ((mmio_read_32(reg) & mask) != val) {
		if (timeout_elapsed(timeout)) {
			return (mmio_read_32(reg) & mask) == val;
		}
	}

	return true;
}

/*
 * The part of the setup that is lost when MCUSYS loses its power: do not wait
 * for the CPUs, nor switch a cluster off with its last CPU.
 */
static void setup_mcusys(void)
{
	unsigned int cluster, cpu;

	/* The preloader forces everything on: let go in two steps */
	mmio_clrbits_32(MCUCFG_MCU_ALL_PWR_ON_CTRL, BIT_32(2));
	mmio_clrbits_32(MCUCFG_MCU_ALL_PWR_ON_CTRL, BIT_32(1));

	for (cluster = 0U; cluster < PLATFORM_CLUSTER_COUNT; cluster++) {
		mmio_setbits_32(clusters[cluster].spmc,
				SPMC_SW_COQ_DIS | SPMC_SW_NO_WAIT_Q);

		for (cpu = 0U; cpu < PLATFORM_MAX_CPUS_PER_CLUSTER; cpu++) {
			mmio_setbits_32(clusters[cluster].cpu_spmc +
					(cpu * 4U), SPMC_SW_NO_WAIT_Q);
		}
	}
}

/* Hand the power controls to the SPMCs, from the first CPU at boot */
void spmc_init(void)
{
	unsigned int cluster, cpu;

	setup_mcusys();

	mmio_write_32(SPM_POWERON_CONFIG_EN,
		      SPM_KEY | SPM_BCLK_CG_EN | SPM_MD_BCLK_CG_EN);
	mmio_write_32(SPM_BYPASS_SPMC, 0U);

	for (cluster = 0U; cluster < PLATFORM_CLUSTER_COUNT; cluster++) {
		/* Only a power control without a SPMC uses the second switch */
		mmio_clrbits_32(clusters[cluster].pwr_con, PWR_ON_2ND);
		for (cpu = 0U; cpu < PLATFORM_MAX_CPUS_PER_CLUSTER; cpu++) {
			mmio_clrbits_32(cpu_pwr_con(cluster, cpu), PWR_ON_2ND);
			/* This code runs on the very first CPU */
			if ((cluster != 0U) || (cpu != 0U)) {
				mmio_setbits_32(cpu_pwr_con(cluster, cpu),
						PWR_RST_B);
			}
		}
	}

	mmio_setbits_32(clusters[1].pwr_con, PWR_RST_B);
	mmio_clrbits_32(clusters[1].pwr_con, PWR_CLK_DIS);
}

/* MCUSYS comes back from system suspend with its reset values */
void spmc_resume(void)
{
	setup_mcusys();
}

/* The CPU that the SPM firmware powers up when the system wakes up */
void spmc_set_resume_cpu(unsigned int core_pos)
{
	const unsigned int cluster = core_pos / PLATFORM_MAX_CPUS_PER_CLUSTER;
	const unsigned int cpu = core_pos % PLATFORM_MAX_CPUS_PER_CLUSTER;

	assert(core_pos < PLATFORM_CORE_COUNT);

	mmio_write_32(SPM_ROOT_CPUTOP_ADDR,
		      (uint32_t)clusters[cluster].pwr_con);
	mmio_write_32(SPM_ROOT_CORE_ADDR, (uint32_t)cpu_pwr_con(cluster, cpu));
}

bool spmc_cluster_powered(unsigned int cluster)
{
	assert(cluster < PLATFORM_CLUSTER_COUNT);

	return (mmio_read_32(SPM_PWR_STATUS) & clusters[cluster].status) != 0U;
}

bool spmc_cluster_on(unsigned int cluster)
{
	assert(cluster < PLATFORM_CLUSTER_COUNT);

	mmio_setbits_32(clusters[cluster].pwr_con, PWR_ON);
	if (!wait_bits(SPM_PWR_STATUS, clusters[cluster].status,
		       clusters[cluster].status, SWITCH_TIMEOUT_US)) {
		return false;
	}

	mmio_write_32(INFRA_PROTECT_1_CLR, clusters[cluster].protect);

	return true;
}

/*
 * Power down a cluster, all CPUs of which are, from the other one. If that
 * fails the cluster stays usable.
 */
bool spmc_cluster_off(unsigned int cluster)
{
	uint32_t protect;

	assert(cluster < PLATFORM_CLUSTER_COUNT);
	protect = clusters[cluster].protect;

	mmio_write_32(INFRA_PROTECT_1_SET, protect);
	if (!wait_bits(INFRA_PROTECT_1_STA, protect, protect,
		       SWITCH_TIMEOUT_US)) {
		mmio_write_32(INFRA_PROTECT_1_CLR, protect);
		return false;
	}

	mmio_clrbits_32(clusters[cluster].pwr_con, PWR_ON);
	if (!wait_bits(SPM_PWR_STATUS, clusters[cluster].status, 0U,
		       SWITCH_TIMEOUT_US)) {
		(void)spmc_cluster_on(cluster);
		return false;
	}

	return true;
}

bool spmc_cpu_powered(unsigned int cluster, unsigned int cpu)
{
	assert(cluster < PLATFORM_CLUSTER_COUNT);
	assert(cpu < PLATFORM_MAX_CPUS_PER_CLUSTER);

	return (mmio_read_32(SPM_PWR_STATUS) & cpu_status(cluster, cpu)) != 0U;
}

/* Where a CPU starts, in AArch64, the next time it leaves reset */
void spmc_cpu_set_entry(unsigned int cluster, unsigned int cpu,
			uintptr_t entry)
{
	assert(cluster < PLATFORM_CLUSTER_COUNT);
	assert(cpu < PLATFORM_MAX_CPUS_PER_CLUSTER);
	assert(entry <= UINT32_MAX);

	mmio_setbits_32(clusters[cluster].aa64,
			BIT_32(MCUCFG_AA64NAA32_SHIFT + cpu));
	mmio_write_32(clusters[cluster].entry +
		      (cpu << MCUCFG_BOOTADDR_STRIDE_SHIFT), (uint32_t)entry);
}

/* Power up a CPU of a powered cluster */
bool spmc_cpu_on(unsigned int cluster, unsigned int cpu, uintptr_t entry)
{
	spmc_cpu_set_entry(cluster, cpu, entry);

	mmio_setbits_32(cpu_pwr_con(cluster, cpu), PWR_RST_B);
	mmio_setbits_32(cpu_pwr_con(cluster, cpu), PWR_ON);

	return wait_bits(SPM_PWR_STATUS, cpu_status(cluster, cpu),
			 cpu_status(cluster, cpu), SWITCH_TIMEOUT_US);
}

/*
 * Power down another CPU, which is on its way to its last WFI. If that fails
 * the CPU keeps its power.
 */
bool spmc_cpu_off(unsigned int cluster, unsigned int cpu)
{
	uint32_t wfi;

	assert(cluster < PLATFORM_CLUSTER_COUNT);
	assert(cpu < PLATFORM_MAX_CPUS_PER_CLUSTER);

	wfi = CPU_IDLE_STA_WFI((cluster * PLATFORM_MAX_CPUS_PER_CLUSTER) +
			       cpu);
	if (!wait_bits(SPM_CPU_IDLE_STA, wfi, wfi, WFI_TIMEOUT_US)) {
		return false;
	}

	mmio_clrbits_32(cpu_pwr_con(cluster, cpu), PWR_ON);
	if (!wait_bits(SPM_PWR_STATUS, cpu_status(cluster, cpu), 0U,
		       SWITCH_TIMEOUT_US)) {
		mmio_setbits_32(cpu_pwr_con(cluster, cpu), PWR_ON);
		return false;
	}

	mmio_clrbits_32(cpu_pwr_con(cluster, cpu), PWR_RST_B);

	return true;
}
