/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <errno.h>
#include <stdint.h>

#include <common/debug.h>
#include <common/runtime_svc.h>
#include <lib/smccc.h>

#include <mtk_sip_svc.h>
#include <plat_sip_calls.h>
#include <plat_tee.h>
#include <spm_fw.h>
#include <spm_vcorefs.h>

static uintptr_t mtk_sip_spm_args(void *handle, u_register_t cmd,
				  u_register_t addr, u_register_t size)
{
	int ret;

	if (cmd != SPM_ARGS_SPMFW_INIT) {
		SMC_RET1(handle, (u_register_t)(long)MTK_SIP_E_NOT_SUPPORTED);
	}

	switch (spm_fw_load((uintptr_t)addr, (size_t)size)) {
	case 0:
		ret = MTK_SIP_E_SUCCESS;
		break;
	case -EPERM:
		ret = MTK_SIP_E_PERMISSION_DENY;
		break;
	case -ENOENT:
		ret = MTK_SIP_E_NOT_SUPPORTED;
		break;
	default:
		ret = MTK_SIP_E_INVALID_PARAM;
		break;
	}

	SMC_RET1(handle, (u_register_t)(long)ret);
}

static uintptr_t mtk_sip_vcorefs_control(void *handle, u_register_t cmd,
					 u_register_t x2, u_register_t x3)
{
	uint32_t fw_idx = 0U;
	int ret;

	spm_fw_close_window();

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

/*
 * Hand a device key to the secure world (Trusty's hardware key service), up
 * to 24 bytes per call. The normal world gets nothing, not even a sign that
 * the call exists.
 */
static uintptr_t mt6765_sip_tee_get_key(void *handle, u_register_t id,
					u_register_t offset,
					u_register_t flags)
{
	uint64_t part[MT6765_TEE_KEY_PART_WORDS];
	int ret;

	if (is_caller_non_secure(flags)) {
		SMC_RET1(handle, SMC_UNK);
	}

	if (offset > UINT32_MAX) {
		SMC_RET1(handle, (u_register_t)(long)MTK_SIP_E_INVALID_PARAM);
	}

	ret = mt6765_tee_get_key((uint32_t)id, (uint32_t)offset, part);
	if (ret < 0) {
		SMC_RET1(handle, (u_register_t)(long)MTK_SIP_E_INVALID_PARAM);
	}

	SMC_RET4(handle, (u_register_t)ret, part[0], part[1], part[2]);
}

/*
 * The root of trust from BL33 (see MT6765_SIP_BOOT_INFO_SET): written and
 * committed from the normal world, read back from the secure world only.
 */
static uintptr_t mt6765_sip_boot_info_set(void *handle, u_register_t offset,
					  u_register_t x2, u_register_t x3,
					  u_register_t x4, u_register_t flags)
{
	const uint64_t part[MT6765_TEE_KEY_PART_WORDS] = { x2, x3, x4 };
	int ret;

	if (!is_caller_non_secure(flags)) {
		SMC_RET1(handle, SMC_UNK);
	}

	if (offset > UINT32_MAX) {
		SMC_RET1(handle, (u_register_t)(long)MTK_SIP_E_INVALID_PARAM);
	}

	ret = mt6765_boot_info_set((uint32_t)offset, part);
	if (ret == -EPERM) {
		SMC_RET1(handle, (u_register_t)(long)MTK_SIP_E_PERMISSION_DENY);
	} else if (ret == -ENOTSUP) {
		SMC_RET1(handle, (u_register_t)(long)MTK_SIP_E_NOT_SUPPORTED);
	} else if (ret != 0) {
		SMC_RET1(handle, (u_register_t)(long)MTK_SIP_E_INVALID_PARAM);
	}

	SMC_RET1(handle, MTK_SIP_E_SUCCESS);
}

static uintptr_t mt6765_sip_boot_info_commit(void *handle, u_register_t size,
					     u_register_t flags)
{
	int ret;

	if (!is_caller_non_secure(flags)) {
		SMC_RET1(handle, SMC_UNK);
	}

	ret = mt6765_boot_info_commit((size > UINT32_MAX) ?
				      UINT32_MAX : (uint32_t)size);
	if (ret == -EPERM) {
		SMC_RET1(handle, (u_register_t)(long)MTK_SIP_E_PERMISSION_DENY);
	} else if (ret == -ENOTSUP) {
		SMC_RET1(handle, (u_register_t)(long)MTK_SIP_E_NOT_SUPPORTED);
	} else if (ret != 0) {
		SMC_RET1(handle, (u_register_t)(long)MTK_SIP_E_INVALID_PARAM);
	}

	SMC_RET1(handle, MTK_SIP_E_SUCCESS);
}

static uintptr_t mt6765_sip_tee_get_boot_info(void *handle,
					      u_register_t offset,
					      u_register_t flags)
{
	uint64_t part[MT6765_TEE_KEY_PART_WORDS];
	int ret;

	if (is_caller_non_secure(flags)) {
		SMC_RET1(handle, SMC_UNK);
	}

	if (offset > UINT32_MAX) {
		SMC_RET1(handle, (u_register_t)(long)MTK_SIP_E_INVALID_PARAM);
	}

	ret = mt6765_tee_get_boot_info((uint32_t)offset, part);
	if ((ret == -EAGAIN) || (ret == -ENOTSUP)) {
		SMC_RET1(handle, (u_register_t)(long)MTK_SIP_E_NOT_SUPPORTED);
	} else if (ret < 0) {
		SMC_RET1(handle, (u_register_t)(long)MTK_SIP_E_INVALID_PARAM);
	}

	SMC_RET4(handle, (u_register_t)ret, part[0], part[1], part[2]);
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
	switch (smc_fid) {
	case MTK_SIP_KERNEL_SPM_ARGS_AARCH64:
		return mtk_sip_spm_args(handle, x1, x2, x3);
	case MTK_SIP_VCOREFS_CONTROL_AARCH64:
		return mtk_sip_vcorefs_control(handle, x1, x2, x3);
	case MT6765_SIP_TEE_GET_KEY_AARCH64:
		return mt6765_sip_tee_get_key(handle, x1, x2, flags);
	case MT6765_SIP_BOOT_INFO_SET_AARCH64:
		return mt6765_sip_boot_info_set(handle, x1, x2, x3, x4, flags);
	case MT6765_SIP_BOOT_INFO_COMMIT_AARCH64:
		return mt6765_sip_boot_info_commit(handle, x1, flags);
	case MT6765_SIP_TEE_GET_BOOT_INFO_AARCH64:
		return mt6765_sip_tee_get_boot_info(handle, x1, flags);
	default:
		break;
	}

	SMC_RET1(handle, SMC_UNK);
}
