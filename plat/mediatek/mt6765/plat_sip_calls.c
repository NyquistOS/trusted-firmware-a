/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <stdint.h>

#include <common/runtime_svc.h>
#include <lib/smccc.h>

#include <mtk_sip_svc.h>
#include <plat_private.h>
#include <plat_sip_calls.h>
#include <rng_plat.h>

static uintptr_t mtk_sip_get_rnd(void *handle, u_register_t magic)
{
	uint32_t val[4];

	if ((magic != MTK_SIP_GET_RND_MAGIC) ||
	    (mtk_trng_read(val, 4U) != 0)) {
		SMC_RET4(handle, 0U, 0U, 0U, 0U);
	}

	SMC_RET4(handle, val[0], val[1], val[2], val[3]);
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
	case MTK_SIP_KERNEL_GET_RND_AARCH32:
	case MTK_SIP_KERNEL_GET_RND_AARCH64:
		return mtk_sip_get_rnd(handle, x1);
	default:
		break;
	}

	SMC_RET1(handle, SMC_UNK);
}
