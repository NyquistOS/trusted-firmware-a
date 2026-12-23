/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef PLAT_SIP_CALLS_H
#define PLAT_SIP_CALLS_H

#include <lib/utils_def.h>

#define MTK_PLAT_SIP_NUM_CALLS		U(6)

/*
 * The SPM firmware, from BL33 only, once, before it starts the OS: x1 =
 * SPM_ARGS_SPMFW_INIT, x2 = address of the "spmfw" partition payload, x3 = its
 * size, both 0 if there is none. Returns MTK_SIP_E_SUCCESS,
 * MTK_SIP_E_INVALID_PARAM for a bad payload, MTK_SIP_E_NOT_SUPPORTED if it has
 * no firmware for this DRAM, or MTK_SIP_E_PERMISSION_DENY when too late.
 */
#define MTK_SIP_KERNEL_SPM_ARGS_AARCH64		U(0xc200022a)

#define SPM_ARGS_SPMFW_INIT			U(1)

/*
 * Vcore DVFS, made by the Linux DVFSRC driver (mtk-dvfsrc) when it probes,
 * x1 the command:
 * - INIT (x2 flags: bit 0 keeps Vcore scaling off, bit 1 DRAM frequency
 *   scaling; x3 Vcore mode: 0 nominal, 1 high, 2 low, 3 aging margin) sets
 *   the DVFSRC up and holds it at its top level. Returns 0 and the index of
 *   the SPM firmware, which tells the DRAM type, in x1, -1 for a bad
 *   Vcore mode or if the PCM could not take the new scenario, -2 without the
 *   SPM firmware or with the DVFSRC clock gated;
 * - START releases the hold. Returns 0, or -2 before INIT.
 * Other commands return -2.
 */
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
