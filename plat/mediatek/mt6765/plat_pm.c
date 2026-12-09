/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <assert.h>

#include <arch_helpers.h>
#include <common/debug.h>
#include <lib/psci/psci.h>
#include <plat/common/platform.h>

#include <mtspmc.h>
#include <plat_private.h>
#include <platform_def.h>
#include <pmic.h>
#include <rgu.h>

#define MTK_LOCAL_STATE_RUN	U(0)
#define MTK_LOCAL_STATE_RET	U(1)
#define MTK_LOCAL_STATE_OFF	U(2)

/* Time a CPU that was just turned off may take to reach WFI */
#define CPU_PWR_OFF_TIMEOUT_US	U(10000)

static uintptr_t secure_entrypoint;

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

	if (!spm_get_cluster_powerstate(cluster)) {
		spm_poweron_cluster(cluster);
	}

	/* A CPU that has just been turned off may still be on its way down */
	if (!spm_wait_cpu_power_off(cluster, cpu, CPU_PWR_OFF_TIMEOUT_US)) {
		ERROR("CPU 0x%lx did not power down\n", mpidr);
		return PSCI_E_INTERN_FAIL;
	}

	mcucfg_init_archstate(cluster, cpu, true);
	mcucfg_set_bootaddr(cluster, cpu, secure_entrypoint);
	spm_poweron_cpu(cluster, cpu);

	return PSCI_E_SUCCESS;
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
 * reaches STANDBYWFI. Cluster power down is not implemented: the cluster
 * stays powered, with its L2 cleaned by the PSCI library and outside the
 * coherency domain, until one of its CPUs is turned on again.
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

static int plat_mtk_validate_power_state(unsigned int power_state,
					 psci_power_state_t *req_state)
{
	/* Only CPU retention (WFI) is supported */
	if ((psci_get_pstate_type(power_state) != PSTATE_TYPE_STANDBY) ||
	    (psci_get_pstate_pwrlvl(power_state) != MPIDR_AFFLVL0) ||
	    (psci_get_pstate_id(power_state) != 0U)) {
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
