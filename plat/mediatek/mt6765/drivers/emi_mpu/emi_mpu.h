/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef EMI_MPU_H
#define EMI_MPU_H

#include <stdbool.h>
#include <stdint.h>

#include <lib/utils_def.h>
#include <platform_def.h>

/*
 * EMI MPU: DRAM access control by bus master domain. Each region covers a
 * 64 KiB aligned DRAM range and gives each of the 16 domains one of the
 * permissions below. The CPUs are domain 0. A region can be locked, after
 * which it cannot be changed until the next reset.
 */
#define EMI_MPU_REGION_NUM		U(32)
#define EMI_MPU_DOMAIN_NUM		U(16)
#define EMI_MPU_DGROUP_NUM		(EMI_MPU_DOMAIN_NUM / U(8))
#define EMI_MPU_ALIGN_BITS		U(16)

#define EMI_MPU_SA(region)		(EMI_MPU_BASE + U(0x100) + ((region) * 4U))
#define EMI_MPU_EA(region)		(EMI_MPU_BASE + U(0x200) + ((region) * 4U))
#define EMI_MPU_APC(region, dgroup)	(EMI_MPU_BASE + U(0x300) +		\
					 ((region) * 4U) + ((dgroup) * U(0x100)))
#define EMI_MPU_APC_LOCK		BIT_32(31)

/* Per-domain permissions */
#define NO_PROTECTION			U(0)
#define SEC_RW				U(1)
#define SEC_RW_NSEC_R			U(2)
#define SEC_RW_NSEC_W			U(3)
#define SEC_R_NSEC_R			U(4)
#define FORBIDDEN			U(5)
#define SEC_R_NSEC_RW			U(6)

#define LOCK				U(1)
#define UNLOCK				U(0)

#define SET_ACCESS_PERMISSION(apc_ary, lock, d15, d14, d13, d12, d11, d10, \
			      d9, d8, d7, d6, d5, d4, d3, d2, d1, d0)	\
do {									\
	(apc_ary)[1] =							\
		((uint32_t)(d15) << 21) | ((uint32_t)(d14) << 18) |	\
		((uint32_t)(d13) << 15) | ((uint32_t)(d12) << 12) |	\
		((uint32_t)(d11) << 9) | ((uint32_t)(d10) << 6) |	\
		((uint32_t)(d9) << 3) | (uint32_t)(d8);			\
	(apc_ary)[0] =							\
		((uint32_t)(d7) << 21) | ((uint32_t)(d6) << 18) |	\
		((uint32_t)(d5) << 15) | ((uint32_t)(d4) << 12) |	\
		((uint32_t)(d3) << 9) | ((uint32_t)(d2) << 6) |		\
		((uint32_t)(d1) << 3) | (uint32_t)(d0) |			\
		((uint32_t)(lock) << 31);				\
} while (false)

/*
 * Region numbers follow MediaTek's allocation on this SoC: 0 for a Trusted
 * OS, 1 for BL31, 3 for the SSPM firmware (set by the preloader), 9 - 16 for
 * the modem (set by LK) and 31 for the default AP region (set by Linux).
 */
#define EMI_MPU_REGION_BL32		U(0)
#define EMI_MPU_REGION_BL31		U(1)
#define EMI_MPU_REGION_SPM_FW		U(2)

struct emi_region_info_t {
	unsigned long long start;
	unsigned long long end;		/* inclusive */
	unsigned int region;
	unsigned int apc[EMI_MPU_DGROUP_NUM];
};

int emi_mpu_set_protection(const struct emi_region_info_t *region_info);

/* Protect the BL31 memory window from everything but secure CPU accesses */
void emi_mpu_init(void);

#endif /* EMI_MPU_H */
