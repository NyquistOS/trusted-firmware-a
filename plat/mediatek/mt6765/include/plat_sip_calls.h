/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef PLAT_SIP_CALLS_H
#define PLAT_SIP_CALLS_H

#include <lib/utils_def.h>

#define MTK_PLAT_SIP_NUM_CALLS		U(26)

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
 * Vendor Linux SPM driver, for system suspend:
 * - SUSPEND_ARGS: x1 PCM flags, x2 PCM flags 1, x3 PCM timer (32 kHz ticks,
 *   0 for none), x4 resources to keep on;
 * - IRQ0_HANDLER: x1 SPM interrupt status to acknowledge;
 * - AP_MDSRC_REQ: x1 1 to request the modem source clock for the AP, 0 to
 *   release it;
 * - PWR_CTRL_ARGS: x1 scenario (0: suspend), x2 field index, x3 value;
 * - GET_PWR_CTRL_ARGS: x1 scenario, x2 field index; returns the value.
 */
#define MTK_SIP_KERNEL_SPM_SUSPEND_ARGS_AARCH32		U(0x82000220)
#define MTK_SIP_KERNEL_SPM_SUSPEND_ARGS_AARCH64		U(0xc2000220)
#define MTK_SIP_KERNEL_SPM_IRQ0_HANDLER_AARCH32		U(0x82000222)
#define MTK_SIP_KERNEL_SPM_IRQ0_HANDLER_AARCH64		U(0xc2000222)
#define MTK_SIP_KERNEL_SPM_AP_MDSRC_REQ_AARCH32		U(0x82000223)
#define MTK_SIP_KERNEL_SPM_AP_MDSRC_REQ_AARCH64		U(0xc2000223)
#define MTK_SIP_KERNEL_SPM_PWR_CTRL_ARGS_AARCH32	U(0x82000224)
#define MTK_SIP_KERNEL_SPM_PWR_CTRL_ARGS_AARCH64	U(0xc2000224)
#define MTK_SIP_KERNEL_SPM_GET_PWR_CTRL_ARGS_AARCH32	U(0x8200022b)
#define MTK_SIP_KERNEL_SPM_GET_PWR_CTRL_ARGS_AARCH64	U(0xc200022b)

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
/*
 * x2: 1 to arm the PCM watchdog for suspend and stop the TOPRGU one, 0 for
 * the reverse; x3: if not 0, the PCM timer to start from.
 */
#define SPM_ARGS_PCM_WDT			U(8)
/* Set pending the registered interrupts whose wake-up source woke us */
#define SPM_ARGS_IRQ_SMC_SET_PENDING		U(9)
/*
 * x2: SPI to register, x3: its slot (0: infracfg, 1: keypad, 2: modem,
 * 3: display)
 */
#define SPM_ARGS_IRQ_SMC_REG_IRQ		U(10)
/* Accepted and ignored: BL31 does not mask the GIC for the OS in suspend */
#define SPM_ARGS_IRQ_SMC_SET_WAKEUP_SOURCES	U(11)
#define SPM_ARGS_IRQ_SMC_BACKUP			U(12)
#define SPM_ARGS_IRQ_SMC_RESTORE		U(13)

/*
 * Vcore DVFS, made by the Linux DVFSRC driver (mtk-dvfsrc) when it probes,
 * x1 the command:
 * - INIT (x2 flags: bit 0 keeps Vcore scaling off, bit 1 DRAM frequency
 *   scaling; x3 Vcore mode: 0 nominal, 1 high, 2 low, 3 aging margin) sets
 *   the DVFSRC up and holds it at its top level. Returns 0 and the index of
 *   the SPM firmware (SPM_ARGS_SPMFW_IDX, the DRAM type) in x1, -1 for a bad
 *   Vcore mode or if the PCM could not take the new scenario, -2 without the
 *   SPM firmware or with the DVFSRC clock gated;
 * - START releases the hold. Returns 0, or -2 before INIT.
 * Other commands return -2.
 */
#define MTK_SIP_VCOREFS_CONTROL_AARCH32		U(0x82000506)
#define MTK_SIP_VCOREFS_CONTROL_AARCH64		U(0xc2000506)

#define VCOREFS_CMD_INIT			U(0)
#define VCOREFS_CMD_START			U(1)

/*
 * Secure world only: get a per-device key that the preloader derived from the
 * hardware key, for Trusty's hardware key service. x1 = MT6765_TEE_KEY_*,
 * x2 = byte offset into the key (a multiple of 8). Returns the key size in x0
 * and up to 24 key bytes from that offset in x1 - x3 (little endian), or a
 * negative error in x0.
 */
#define MT6765_SIP_TEE_GET_KEY_AARCH64		U(0xc2000600)

/*
 * The root of trust verified boot established, from BL33 to Trusty's KeyMint
 * (struct mt6765_boot_info in plat_tee.h). BL33 writes it right before it
 * starts the OS, then commits it; from then on it cannot change until the
 * next reset. The normal world cannot read it back.
 * - BOOT_INFO_SET (normal world, before the commit): x1 = byte offset into
 *   the record (a multiple of 8), x2 - x4 = up to 24 bytes from there (little
 *   endian; bytes past the end of the record are ignored). Returns
 *   MTK_SIP_E_SUCCESS, MTK_SIP_E_INVALID_PARAM for a bad offset, or
 *   MTK_SIP_E_PERMISSION_DENY once committed.
 * - BOOT_INFO_COMMIT (normal world): x1 = record size. Returns
 *   MTK_SIP_E_SUCCESS, MTK_SIP_E_INVALID_PARAM for a wrong size or a record
 *   that does not hold together (it is kept writable then), or
 *   MTK_SIP_E_PERMISSION_DENY once committed.
 * - TEE_GET_BOOT_INFO (secure world only): x1 = byte offset (a multiple of
 *   8). Returns the record size in x0 and up to 24 bytes from that offset in
 *   x1 - x3, MTK_SIP_E_NOT_SUPPORTED before the commit, or
 *   MTK_SIP_E_INVALID_PARAM for a bad offset.
 */
#define MT6765_SIP_BOOT_INFO_SET_AARCH64	U(0xc2000601)
#define MT6765_SIP_BOOT_INFO_COMMIT_AARCH64	U(0xc2000602)
#define MT6765_SIP_TEE_GET_BOOT_INFO_AARCH64	U(0xc2000603)

#endif /* PLAT_SIP_CALLS_H */
