/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <stdint.h>

#include <common/debug.h>
#include <common/runtime_svc.h>
#include <lib/smccc.h>

#include <mtk_sip_svc.h>
#include <plat_private.h>
#include <plat_sip_calls.h>
#include <rng_plat.h>
#include <spm.h>
#include <spm_suspend.h>
#include <spm_vcorefs.h>

static uintptr_t mtk_sip_get_rnd(void *handle, u_register_t magic)
{
	uint32_t val[4];

	if ((magic != MTK_SIP_GET_RND_MAGIC) ||
	    (mtk_trng_read(val, 4U) != 0)) {
		SMC_RET4(handle, 0U, 0U, 0U, 0U);
	}

	SMC_RET4(handle, val[0], val[1], val[2], val[3]);
}

static uintptr_t mtk_sip_spm_args(void *handle, u_register_t cmd,
				  u_register_t x2, u_register_t x3)
{
	int ret = MTK_SIP_E_SUCCESS;

	if (cmd != SPM_ARGS_SPMFW_INIT) {
		spm_fw_lock();
	}

	switch (cmd) {
	case SPM_ARGS_SPMFW_INIT:
		ret = spm_fw_load((uintptr_t)x2, (size_t)x3);
		break;
	case SPM_ARGS_SPMFW_IDX:
		if ((int)x2 != spm_fw_index()) {
			WARN("SPM: the OS expects firmware %d, not %d\n",
			     (int)x2, spm_fw_index());
		}
		break;
	case SPM_ARGS_PCM_WDT:
		spm_suspend_pcm_wdt(x2 != 0U, (uint32_t)x3);
		break;
	case SPM_ARGS_IRQ_SMC_SET_PENDING:
		spm_suspend_set_pending_irqs();
		break;
	case SPM_ARGS_IRQ_SMC_REG_IRQ:
		ret = spm_suspend_reg_irq((uint32_t)x2, (uint32_t)x3);
		break;
	case SPM_ARGS_IRQ_SMC_SET_WAKEUP_SOURCES:
	case SPM_ARGS_IRQ_SMC_BACKUP:
	case SPM_ARGS_IRQ_SMC_RESTORE:
		break;
	default:
		ret = MTK_SIP_E_NOT_SUPPORTED;
		break;
	}

	SMC_RET1(handle, (u_register_t)(long)ret);
}

static uintptr_t mtk_sip_vcorefs_control(void *handle, u_register_t cmd,
					 u_register_t x2, u_register_t x3)
{
	uint32_t fw_idx = 0U;
	int ret;

	spm_fw_lock();

	switch (cmd) {
	case VCOREFS_CMD_INIT:
		ret = spm_vcorefs_init((uint32_t)x2, (uint32_t)x3, &fw_idx);
		break;
	case VCOREFS_CMD_START:
		ret = spm_vcorefs_start();
		break;
	default:
		ret = MTK_SIP_E_NOT_SUPPORTED;
		break;
	}

	SMC_RET2(handle, (u_register_t)(long)ret, fw_idx);
}

uintptr_t mediatek_plat_sip_handler(uint32_t smc_fid,
				    u_register_t x1,
				    u_register_t x2,
				    u_register_t x3,
				    u_register_t x4,
				    void *cookie,
				    void *handle,
				    u_register_t flags)
{
	int ret;

	switch (smc_fid) {
	case MTK_SIP_POWER_DOWN_CLUSTER_AARCH32:
	case MTK_SIP_POWER_DOWN_CLUSTER_AARCH64:
		ret = plat_mtk_cluster_pwr_off((unsigned int)x1);
		SMC_RET1(handle, (ret == 0) ? MTK_SIP_E_SUCCESS :
					      MTK_SIP_E_INVALID_PARAM);
	case MTK_SIP_POWER_DOWN_CORE_AARCH32:
	case MTK_SIP_POWER_DOWN_CORE_AARCH64:
		ret = plat_mtk_cpu_wait_pwr_off((unsigned int)x1);
		SMC_RET1(handle, (ret == 0) ? MTK_SIP_E_SUCCESS :
					      MTK_SIP_E_INVALID_PARAM);
	case MTK_SIP_KERNEL_SPM_SUSPEND_ARGS_AARCH32:
	case MTK_SIP_KERNEL_SPM_SUSPEND_ARGS_AARCH64:
		spm_fw_lock();
		spm_suspend_args((uint32_t)x1, (uint32_t)x2, (uint32_t)x3,
				 (uint32_t)x4);
		SMC_RET1(handle, MTK_SIP_E_SUCCESS);
	case MTK_SIP_KERNEL_SPM_IRQ0_HANDLER_AARCH32:
	case MTK_SIP_KERNEL_SPM_IRQ0_HANDLER_AARCH64:
		spm_fw_lock();
		spm_irq0_handler((uint32_t)x1);
		SMC_RET1(handle, MTK_SIP_E_SUCCESS);
	case MTK_SIP_KERNEL_SPM_AP_MDSRC_REQ_AARCH32:
	case MTK_SIP_KERNEL_SPM_AP_MDSRC_REQ_AARCH64:
		spm_fw_lock();
		spm_ap_mdsrc_req(x1 != 0U);
		SMC_RET1(handle, MTK_SIP_E_SUCCESS);
	case MTK_SIP_KERNEL_SPM_PWR_CTRL_ARGS_AARCH32:
	case MTK_SIP_KERNEL_SPM_PWR_CTRL_ARGS_AARCH64:
		spm_fw_lock();
		ret = spm_pwr_ctrl_set((unsigned int)x1, (unsigned int)x2,
				       (uint32_t)x3);
		SMC_RET1(handle, (u_register_t)(long)ret);
	case MTK_SIP_KERNEL_SPM_GET_PWR_CTRL_ARGS_AARCH32:
	case MTK_SIP_KERNEL_SPM_GET_PWR_CTRL_ARGS_AARCH64:
		spm_fw_lock();
		SMC_RET1(handle, spm_pwr_ctrl_get((unsigned int)x1,
						  (unsigned int)x2));
	case MTK_SIP_KERNEL_SPM_FIRMWARE_STATUS_AARCH32:
	case MTK_SIP_KERNEL_SPM_FIRMWARE_STATUS_AARCH64:
		spm_fw_lock();
		SMC_RET1(handle, spm_fw_status());
	case MTK_SIP_KERNEL_SPM_ARGS_AARCH32:
	case MTK_SIP_KERNEL_SPM_ARGS_AARCH64:
		return mtk_sip_spm_args(handle, x1, x2, x3);
	case MTK_SIP_VCOREFS_CONTROL_AARCH32:
	case MTK_SIP_VCOREFS_CONTROL_AARCH64:
		return mtk_sip_vcorefs_control(handle, x1, x2, x3);
	case MTK_SIP_KERNEL_GET_RND_AARCH32:
	case MTK_SIP_KERNEL_GET_RND_AARCH64:
		return mtk_sip_get_rnd(handle, x1);
	default:
		break;
	}

	SMC_RET1(handle, SMC_UNK);
}
