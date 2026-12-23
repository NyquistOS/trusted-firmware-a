/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <assert.h>

#include <arch_helpers.h>
#include <common/debug.h>
#include <drivers/arm/gic.h>
#include <lib/psci/psci.h>
#include <lib/psci/psci_lib.h>
#include <lib/spinlock.h>
#include <plat/common/platform.h>

#include <mtspmc.h>
#include <plat_private.h>
#include <platform_def.h>
#include <pmic.h>
#include <rgu.h>
#include <spm.h>
#include <spm_fw.h>
#include <spm_suspend.h>

#define MTK_LOCAL_STATE_RUN	U(0)
#define MTK_LOCAL_STATE_RET	U(1)
#define MTK_LOCAL_STATE_OFF	U(2)

/* CPU_SUSPEND StateID of CPU standby in MediaTek's device trees */
#define MTK_PSTATE_ID_STANDBY	U(1)

static uintptr_t secure_entrypoint;

/* Serialises cluster power down against CPU power up */
static spinlock_t cluster_pwr_lock;

static void plat_cpu_standby(plat_local_state_t cpu_state)
{
	u_register_t scr;

	assert(cpu_state == MTK_LOCAL_STATE_RET);

	/* Let pending IRQs/FIQs wake the CPU even though they are masked */
	scr = read_scr_el3();
	write_scr_el3(scr | SCR_IRQ_BIT | SCR_FIQ_BIT);
	isb();
	dsb();
	wfi();
	write_scr_el3(scr);
}

static int plat_mtk_pwr_domain_on(u_register_t mpidr)
{
	unsigned int cpu = MPIDR_AFFLVL0_VAL(mpidr);
	unsigned int cluster = MPIDR_AFFLVL1_VAL(mpidr);
	int ret = PSCI_E_INTERN_FAIL;

	/* The OS is running: BL33 can no longer hand over the SPM firmware */
	spm_fw_close_window();

	spin_lock(&cluster_pwr_lock);

	/*
	 * A CPU that was turned off is still powered, in WFI, unless the OS
	 * asked for its AFFINITY_INFO since: power it down first, so that it
	 * starts again from its reset.
	 */
	if (!spmc_cluster_powered(cluster) && !spmc_cluster_on(cluster)) {
		ERROR("Cluster %u did not power up\n", cluster);
	} else if (spmc_cpu_powered(cluster, cpu) &&
		   !spmc_cpu_off(cluster, cpu)) {
		ERROR("CPU 0x%lx did not power down\n", mpidr);
	} else if (!spmc_cpu_on(cluster, cpu, secure_entrypoint)) {
		ERROR("CPU 0x%lx did not power up\n", mpidr);
	} else {
		ret = PSCI_E_SUCCESS;
	}

	spin_unlock(&cluster_pwr_lock);

	return ret;
}

static void plat_mtk_pwr_domain_on_finish(const psci_power_state_t *state)
{
	u_register_t mpidr = read_mpidr();

	if (state->pwr_domain_state[MPIDR_AFFLVL1] == MTK_LOCAL_STATE_OFF) {
		plat_mtk_enable_scu(mpidr);
		plat_mtk_cci_enable();
	}
}

/*
 * The CPU is removed from coherency here, and its cluster with it when it is
 * the last CPU of the cluster, its L2 cleaned by the PSCI library. The CPU
 * then waits in WFI for another CPU to remove its power: neither a CPU nor a
 * cluster can do it itself on this SoC, see plat_mtk_pwr_domain_off_complete().
 */
static void plat_mtk_pwr_domain_off(const psci_power_state_t *state)
{
	u_register_t mpidr = read_mpidr();

	if (state->pwr_domain_state[MPIDR_AFFLVL1] == MTK_LOCAL_STATE_OFF) {
		plat_mtk_cci_disable();
		plat_mtk_disable_scu(mpidr);
	}
}

/*
 * Power down a cluster of another CPU than this one, if none of its CPUs is
 * powered.
 */
static void plat_mtk_cluster_off_if_unused(unsigned int cluster)
{
	unsigned int cpu;

	for (cpu = 0U; cpu < PLATFORM_MAX_CPUS_PER_CLUSTER; cpu++) {
		if (spmc_cpu_powered(cluster, cpu)) {
			return;
		}
	}

	if (spmc_cluster_powered(cluster) && !spmc_cluster_off(cluster)) {
		ERROR("Cluster %u did not power down\n", cluster);
	}
}

/*
 * Power down a CPU that is off, from another CPU, then its cluster if this
 * was its last CPU powered.
 *
 * A CPU cannot remove its own power on this SoC: the SPMC would wait for a
 * handshake that the CPUs never complete, and MediaTek's firmware has another
 * CPU power down a CPU in WFI instead, on request of its Linux CPU hotplug
 * driver. Neither can a cluster: the bus between the cluster and the infra
 * has to be blocked first, which also cuts the path from its CPUs to the SPM.
 * PSCI calls this from the AFFINITY_INFO that the OS makes to learn that a
 * CPU it turned off has gone. A concurrent CPU_ON of another CPU of the
 * cluster waits for the cluster power down to complete, then powers the
 * cluster up again.
 */
static void plat_mtk_pwr_domain_off_complete(u_register_t mpidr)
{
	unsigned int cpu = MPIDR_AFFLVL0_VAL(mpidr);
	unsigned int cluster = MPIDR_AFFLVL1_VAL(mpidr);

	spin_lock(&cluster_pwr_lock);

	if (spmc_cpu_powered(cluster, cpu) && !spmc_cpu_off(cluster, cpu)) {
		ERROR("CPU 0x%lx did not power down\n", mpidr);
	} else if (cluster != MPIDR_AFFLVL1_VAL(read_mpidr())) {
		plat_mtk_cluster_off_if_unused(cluster);
	}

	spin_unlock(&cluster_pwr_lock);
}

/*
 * Power down the other CPUs, all off, that still have power, then the other
 * clusters: the SPM firmware expects them off. Called from the last CPU on,
 * with its data cache off, so without the cluster lock.
 */
static void plat_mtk_suspend_other_cpus(unsigned int own_cluster,
					unsigned int own_cpu)
{
	unsigned int cluster, cpu;

	for (cluster = 0U; cluster < PLATFORM_CLUSTER_COUNT; cluster++) {
		for (cpu = 0U; cpu < PLATFORM_MAX_CPUS_PER_CLUSTER; cpu++) {
			if (((cluster != own_cluster) || (cpu != own_cpu)) &&
			    spmc_cpu_powered(cluster, cpu)) {
				(void)spmc_cpu_off(cluster, cpu);
			}
		}

		if (cluster != own_cluster) {
			plat_mtk_cluster_off_if_unused(cluster);
		}
	}
}

/*
 * SYSTEM_SUSPEND, the only power down state accepted. The SPM firmware powers
 * down this CPU, MCUSYS and the infra once the CPU is in WFI, and resets it
 * into secure_entrypoint on wake-up.
 */
static void plat_mtk_pwr_domain_suspend(const psci_power_state_t *state)
{
	u_register_t mpidr = read_mpidr();
	unsigned int cpu = MPIDR_AFFLVL0_VAL(mpidr);
	unsigned int cluster = MPIDR_AFFLVL1_VAL(mpidr);

	assert(state->pwr_domain_state[PLAT_MAX_PWR_LVL] ==
	       MTK_LOCAL_STATE_OFF);

	spmc_cpu_set_entry(cluster, cpu, secure_entrypoint);

	plat_mtk_cci_disable();
	plat_mtk_disable_scu(mpidr);

	plat_mtk_suspend_other_cpus(cluster, cpu);

	/* The GIC loses its state with MCUSYS */
	gic_save();

	spm_suspend();
}

/*
 * Wait in WFI for the CPU to lose power: from another CPU after CPU_OFF,
 * which may remove it at any point of this loop, from the SPM firmware in
 * suspend, which never lets the CPU leave WFI without a reset.
 */
static void __dead2 plat_mtk_pwr_domain_pwr_down(
	const psci_power_state_t *state)
{
	dsbsy();
	for (;;) {
		wfi();
	}
}

static void plat_mtk_pwr_domain_suspend_finish(const psci_power_state_t *state)
{
	plat_mtk_enable_scu(read_mpidr());
	plat_mtk_cci_enable();

	mt6765_mcusys_init();
	spmc_resume();
	gic_resume();
	spm_suspend_finish();
}

static void plat_mtk_get_sys_suspend_power_state(psci_power_state_t *req_state)
{
	unsigned int lvl;

	spm_fw_close_window();

	/*
	 * Without the SPM firmware nothing would wake the system up: leave
	 * the system level on, for which PSCI denies the request.
	 */
	if (!spm_running()) {
		req_state->pwr_domain_state[MPIDR_AFFLVL0] =
			MTK_LOCAL_STATE_OFF;
		for (lvl = MPIDR_AFFLVL1; lvl <= PLAT_MAX_PWR_LVL; lvl++) {
			req_state->pwr_domain_state[lvl] =
				MTK_LOCAL_STATE_RUN;
		}
		return;
	}

	for (lvl = MPIDR_AFFLVL0; lvl <= PLAT_MAX_PWR_LVL; lvl++) {
		req_state->pwr_domain_state[lvl] = MTK_LOCAL_STATE_OFF;
	}
}

/*
 * CPU standby (WFI) is supported, with a StateID of 0 or of 1, the one
 * MediaTek's device trees use for it.
 *
 * The power down states are not. On this SoC, a CPU or cluster powered down in
 * idle is only powered up again on a wake-up interrupt by the SSPM firmware.
 */
static int plat_mtk_validate_power_state(unsigned int power_state,
					 psci_power_state_t *req_state)
{
	unsigned int id = psci_get_pstate_id(power_state);

	if ((psci_get_pstate_type(power_state) != PSTATE_TYPE_STANDBY) ||
	    (psci_get_pstate_pwrlvl(power_state) != MPIDR_AFFLVL0) ||
	    ((id != 0U) && (id != MTK_PSTATE_ID_STANDBY))) {
		return PSCI_E_INVALID_PARAMS;
	}

	req_state->pwr_domain_state[MPIDR_AFFLVL0] = MTK_LOCAL_STATE_RET;

	return PSCI_E_SUCCESS;
}

static void __dead2 plat_mtk_system_off(void)
{
	INFO("MT6765 system off\n");
	rgu_disable_sysrst_request();
	mt6357_power_off();
}

static void __dead2 plat_mtk_system_reset(void)
{
	INFO("MT6765 system reset\n");
	mt6357_disable_smart_reset();
	rgu_sw_reset();
}

static const plat_psci_ops_t plat_mtk_psci_ops = {
	.cpu_standby			= plat_cpu_standby,
	.pwr_domain_on			= plat_mtk_pwr_domain_on,
	.pwr_domain_on_finish		= plat_mtk_pwr_domain_on_finish,
	.pwr_domain_off			= plat_mtk_pwr_domain_off,
	.pwr_domain_off_complete	= plat_mtk_pwr_domain_off_complete,
	.pwr_domain_suspend		= plat_mtk_pwr_domain_suspend,
	.pwr_domain_pwr_down		= plat_mtk_pwr_domain_pwr_down,
	.pwr_domain_suspend_finish	= plat_mtk_pwr_domain_suspend_finish,
	.get_sys_suspend_power_state	= plat_mtk_get_sys_suspend_power_state,
	.validate_power_state		= plat_mtk_validate_power_state,
	.system_off			= plat_mtk_system_off,
	.system_reset			= plat_mtk_system_reset,
};

int plat_setup_psci_ops(uintptr_t sec_entrypoint,
			const plat_psci_ops_t **psci_ops)
{
	secure_entrypoint = sec_entrypoint;
	*psci_ops = &plat_mtk_psci_ops;

	return 0;
}
