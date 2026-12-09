/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef PLAT_SIP_CALLS_H
#define PLAT_SIP_CALLS_H

#include <lib/utils_def.h>

#define MTK_PLAT_SIP_NUM_CALLS		U(10)

/*
 * CPU hotplug, made by the vendor Linux CPU hotplug driver from a surviving
 * CPU once a CPU, then possibly its whole cluster, is offline:
 * - POWER_DOWN_CLUSTER (x1: cluster) powers down a cluster all CPUs of which
 *   are powered down;
 * - POWER_DOWN_CORE (x1: linear CPU index) waits for a CPU that was turned
 *   off to be powered down.
 * Both return MTK_SIP_E_SUCCESS, or MTK_SIP_E_INVALID_PARAM if refused or
 * timed out.
 */
#define MTK_SIP_POWER_DOWN_CLUSTER_AARCH32	U(0x82000210)
#define MTK_SIP_POWER_DOWN_CLUSTER_AARCH64	U(0xc2000210)
#define MTK_SIP_POWER_DOWN_CORE_AARCH32		U(0x82000212)
#define MTK_SIP_POWER_DOWN_CORE_AARCH64		U(0xc2000212)

/*
 * Four 32-bit words from the TRNG, in x0 - x3, if x1 holds
 * MTK_SIP_GET_RND_MAGIC. All four are 0 on failure. Used by the Linux
 * "arm,sec-rng" driver.
 */
#define MTK_SIP_KERNEL_GET_RND_AARCH32	U(0x8200026a)
#define MTK_SIP_KERNEL_GET_RND_AARCH64	U(0xc200026a)
#define MTK_SIP_GET_RND_MAGIC		U(0x74726e67)	/* "trng" */

/*
 * SPM firmware status: 0 not loaded, 1 loaded, 2 running (always the case
 * once loaded, as BL31 starts the firmware right away).
 */
#define MTK_SIP_KERNEL_SPM_FIRMWARE_STATUS_AARCH32	U(0x82000221)
#define MTK_SIP_KERNEL_SPM_FIRMWARE_STATUS_AARCH64	U(0xc2000221)

/* SPM commands (x1: SPM_ARGS_*, then x2, x3) */
#define MTK_SIP_KERNEL_SPM_ARGS_AARCH32		U(0x8200022a)
#define MTK_SIP_KERNEL_SPM_ARGS_AARCH64		U(0xc200022a)

/*
 * x2: index of the firmware the OS expects (its own DRAM type check), only
 * compared to the one BL31 picked.
 */
#define SPM_ARGS_SPMFW_IDX			U(0)
/*
 * From BL33 only, before any other SPM call or CPU power management call:
 * x2: address of the "spmfw" partition payload, x3: its size. See
 * spm_fw_load().
 */
#define SPM_ARGS_SPMFW_INIT			U(1)

#endif /* PLAT_SIP_CALLS_H */
