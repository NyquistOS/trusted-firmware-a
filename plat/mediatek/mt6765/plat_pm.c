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
#include <spm_suspend.h>

#define MTK_LOCAL_STATE_RUN	U(0)
#define MTK_LOCAL_STATE_RET	U(1)
#define MTK_LOCAL_STATE_OFF	U(2)

/* CPU_SUSPEND StateID of CPU standby in MediaTek's device trees */
#define MTK_PSTATE_ID_STANDBY	U(1)

/*
 * CPU_SUSPEND StateID of system suspend in MediaTek's device trees, with a
 * cluster level power down: the vendor Linux SPM driver enters it from the
 * last CPU on instead of SYSTEM_SUSPEND.
 */
#define MTK_PSTATE_ID_SUSPEND	U(5)

/* Time a CPU that was just turned off may take to reach WFI */
#define CPU_PWR_OFF_TIMEOUT_US	U(10000)

/* Time the bus protection and the cluster power down may each take */
#define CLUSTER_PWR_OFF_TIMEOUT_US	U(1000)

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
	int ret = PSCI_E_SUCCESS;

	/* The OS is running: BL33 can no longer hand over the SPM firmware */
	spm_fw_lock();

	spin_lock(&cluster_pwr_lock);

	if (!spm_get_cluster_powerstate(cluster)) {
		spm_poweron_cluster(cluster);
	}

	/* A CPU that has just been turned off may still be on its way down */
	if (spm_wait_cpu_power_off(cluster, cpu, CPU_PWR_OFF_TIMEOUT_US)) {
		mcucfg_init_archstate(cluster, cpu, true);
		mcucfg_set_bootaddr(cluster, cpu, secure_entrypoint);
		spm_poweron_cpu(cluster, cpu);
	} else {
		ERROR("CPU 0x%lx did not power down\n", mpidr);
		ret = PSCI_E_INTERN_FAIL;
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

	spm_disable_cpu_auto_off(MPIDR_AFFLVL1_VAL(mpidr),
				 MPIDR_AFFLVL0_VAL(mpidr));
}

/*
 * The CPU is removed from coherency here and powered down by the SPMC once it
 * reaches STANDBYWFI. When it is the last CPU of its cluster, the cluster
 * leaves the coherency domain with its L2 cleaned by the PSCI library, but
 * stays powered: see plat_mtk_cluster_pwr_off().
 */
static void plat_mtk_pwr_domain_off(const psci_power_state_t *state)
{
	u_register_t mpidr = read_mpidr();
	unsigned int cpu = MPIDR_AFFLVL0_VAL(mpidr);
	unsigned int cluster = MPIDR_AFFLVL1_VAL(mpidr);

	if (state->pwr_domain_state[MPIDR_AFFLVL1] == MTK_LOCAL_STATE_OFF) {
		plat_mtk_cci_disable();
		plat_mtk_disable_scu(mpidr);
	}

	spm_enable_cpu_auto_off(cluster, cpu);
	spm_set_cpu_power_off(cluster, cpu);
}

/*
 * Power down a cluster after its last CPU was turned off.
 *
 * A cluster cannot remove its own power: the bus between the cluster and the
 * infra has to be blocked first, which also cuts the path from its CPUs to
 * the SPM. MediaTek's firmware does it on request of another CPU, through a
 * SiP call that its Linux CPU hotplug driver makes once a cluster has no CPU
 * left online. The request is only honoured for another cluster all CPUs of
 * which are powered down; a concurrent CPU_ON waits for it to complete and
 * powers the cluster up again.
 */
int plat_mtk_cluster_pwr_off(unsigned int cluster)
{
	unsigned int cpu;
	int ret = 0;

	if ((cluster >= PLATFORM_CLUSTER_COUNT) ||
	    (cluster == MPIDR_AFFLVL1_VAL(read_mpidr()))) {
		return -1;
	}

	spin_lock(&cluster_pwr_lock);

	for (cpu = 0U; cpu < PLATFORM_MAX_CPUS_PER_CLUSTER; cpu++) {
		if (spm_get_cpu_powerstate(cluster, cpu)) {
			ret = -1;
			break;
		}
	}

	if ((ret == 0) && spm_get_cluster_powerstate(cluster) &&
	    !spm_poweroff_cluster(cluster, CLUSTER_PWR_OFF_TIMEOUT_US)) {
		ERROR("Cluster %u did not power down\n", cluster);
		ret = -1;
	}

	spin_unlock(&cluster_pwr_lock);

	return ret;
}

/* Wait for a CPU that was turned off to be powered down */
int plat_mtk_cpu_wait_pwr_off(unsigned int cpu_idx)
{
	if (cpu_idx >= PLATFORM_CORE_COUNT) {
		return -1;
	}

	return spm_wait_cpu_power_off(cpu_idx / PLATFORM_MAX_CPUS_PER_CLUSTER,
				      cpu_idx % PLATFORM_MAX_CPUS_PER_CLUSTER,
				      CPU_PWR_OFF_TIMEOUT_US) ? 0 : -1;
}

/*
 * Power down the clusters, other than this CPU's, that still have power but
 * no CPU on: the SPM firmware expects them off. Called from the last CPU on,
 * with its data cache off, so without the cluster lock.
 */
static void plat_mtk_suspend_other_clusters(unsigned int own_cluster)
{
	unsigned int cluster, cpu;

	for (cluster = 0U; cluster < PLATFORM_CLUSTER_COUNT; cluster++) {
		if ((cluster == own_cluster) ||
		    !spm_get_cluster_powerstate(cluster)) {
			continue;
		}

		for (cpu = 0U; cpu < PLATFORM_MAX_CPUS_PER_CLUSTER; cpu++) {
			if (spm_get_cpu_powerstate(cluster, cpu)) {
				break;
			}
		}

		if (cpu == PLATFORM_MAX_CPUS_PER_CLUSTER) {
			(void)spm_poweroff_cluster(cluster,
						   CLUSTER_PWR_OFF_TIMEOUT_US);
		}
	}
}

/*
 * System suspend, from SYSTEM_SUSPEND or from the vendor CPU_SUSPEND state:
 * the only power down state accepted. The SPM firmware powers down the CPU,
 * MCUSYS and the infra once this CPU is in WFI, and resets the CPU into
 * secure_entrypoint on wake-up.
 */
static void plat_mtk_pwr_domain_suspend(const psci_power_state_t *state)
{
	u_register_t mpidr = read_mpidr();
	unsigned int cpu = MPIDR_AFFLVL0_VAL(mpidr);
	unsigned int cluster = MPIDR_AFFLVL1_VAL(mpidr);

	assert(state->pwr_domain_state[MPIDR_AFFLVL0] == MTK_LOCAL_STATE_OFF);

	mcucfg_init_archstate(cluster, cpu, true);
	mcucfg_set_bootaddr(cluster, cpu, secure_entrypoint);

	/* The SPM firmware, not the SPMC, powers the CPU down */
	spm_disable_cpu_auto_off(cluster, cpu);

	if (state->pwr_domain_state[MPIDR_AFFLVL1] == MTK_LOCAL_STATE_OFF) {
		plat_mtk_cci_disable();
		plat_mtk_disable_scu(mpidr);
	}

	plat_mtk_suspend_other_clusters(cluster);

	/* The GIC loses its state with MCUSYS */
	gic_save();

	spm_suspend();
}

/*
 * Wait in WFI for the CPU to lose power: from the SPMC after CPU_OFF, from
 * the SPM firmware in suspend, which never lets the CPU leave WFI without a
 * reset.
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
	u_register_t mpidr = read_mpidr();

	if (state->pwr_domain_state[MPIDR_AFFLVL1] == MTK_LOCAL_STATE_OFF) {
		plat_mtk_enable_scu(mpidr);
		plat_mtk_cci_enable();
	}

	mt6765_mcusys_init();
	gic_resume();
	spm_suspend_finish();
}

static void plat_mtk_get_sys_suspend_power_state(psci_power_state_t *req_state)
{
	unsigned int lvl;

	spm_fw_lock();

	/*
	 * Without the SPM firmware nothing would wake the system up: leave
	 * the system level on, for which PSCI denies the request.
	 */
	if (spm_fw_status() == SPM_FW_STATUS_NOT_LOADED) {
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
 * MediaTek's device trees use for it, and so is the vendor kernel's system
 * suspend state, once the SPM firmware runs and from the last CPU on.
 *
 * The other power down states are not. On this SoC, a CPU or cluster powered
 * down in idle is only powered up again on a wake-up interrupt by the SSPM
 * firmware (MCDI), only driven by a vendor Linux driver that also enters the
 * SoC idle states (SODI, deep idle) of the SPM firmware.
 */
static int plat_mtk_validate_power_state(unsigned int power_state,
					 psci_power_state_t *req_state)
{
	unsigned int id = psci_get_pstate_id(power_state);
	unsigned int lvl = psci_get_pstate_pwrlvl(power_state);

	spm_fw_lock();

	if (psci_get_pstate_type(power_state) == PSTATE_TYPE_STANDBY) {
		if ((lvl != MPIDR_AFFLVL0) ||
		    ((id != 0U) && (id != MTK_PSTATE_ID_STANDBY))) {
			return PSCI_E_INVALID_PARAMS;
		}

		req_state->pwr_domain_state[MPIDR_AFFLVL0] =
			MTK_LOCAL_STATE_RET;

		return PSCI_E_SUCCESS;
	}

	if ((lvl != MPIDR_AFFLVL1) || (id != MTK_PSTATE_ID_SUSPEND) ||
	    (spm_fw_status() == SPM_FW_STATUS_NOT_LOADED)) {
		return PSCI_E_INVALID_PARAMS;
	}

	if (!psci_is_last_on_cpu_safe(plat_my_core_pos())) {
		return PSCI_E_DENIED;
	}

	req_state->pwr_domain_state[MPIDR_AFFLVL0] = MTK_LOCAL_STATE_OFF;
	req_state->pwr_domain_state[MPIDR_AFFLVL1] = MTK_LOCAL_STATE_OFF;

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
