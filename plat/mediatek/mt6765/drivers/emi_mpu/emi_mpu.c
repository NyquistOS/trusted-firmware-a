/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <common/debug.h>
#include <lib/mmio.h>

#include <emi_mpu.h>

#define EMI_MPU_ALIGN_MASK	((1ULL << EMI_MPU_ALIGN_BITS) - 1ULL)

int emi_mpu_set_protection(const struct emi_region_info_t *region_info)
{
	const unsigned int region = region_info->region;
	uint32_t start, end;
	int dgroup;

	if ((region >= EMI_MPU_REGION_NUM) ||
	    ((region_info->start & EMI_MPU_ALIGN_MASK) != 0ULL) ||
	    ((region_info->end & EMI_MPU_ALIGN_MASK) != EMI_MPU_ALIGN_MASK) ||
	    (region_info->start < DRAM_BASE) ||
	    (region_info->end < region_info->start)) {
		return -1;
	}

	/* A locked region keeps its settings until the next reset */
	if ((mmio_read_32(EMI_MPU_APC(region, 0U)) & EMI_MPU_APC_LOCK) != 0U) {
		return -1;
	}

	/* The addresses are offsets into DRAM, in 64 KiB units */
	start = (uint32_t)((region_info->start - DRAM_BASE) >>
			   EMI_MPU_ALIGN_BITS);
	end = (uint32_t)((region_info->end - DRAM_BASE) >> EMI_MPU_ALIGN_BITS);

	mmio_write_32(EMI_MPU_SA(region), start);
	mmio_write_32(EMI_MPU_EA(region), end);

	/* Group 0 last: it holds the lock bit */
	for (dgroup = (int)EMI_MPU_DGROUP_NUM - 1; dgroup >= 0; dgroup--) {
		mmio_write_32(EMI_MPU_APC(region, (unsigned int)dgroup),
			      region_info->apc[dgroup]);
	}

	return 0;
}

void emi_mpu_init(void)
{
	struct emi_region_info_t bl31 = {
		.start = TZRAM_BASE,
		.end = SPM_FW_BASE - 1U,
		.region = EMI_MPU_REGION_BL31,
	};
	struct emi_region_info_t spm_fw = {
		.start = SPM_FW_BASE,
		.end = SPM_FW_BASE + SPM_FW_SIZE - 1U,
		.region = EMI_MPU_REGION_SPM_FW,
	};

	SET_ACCESS_PERMISSION(bl31.apc, LOCK,
			      FORBIDDEN, FORBIDDEN, FORBIDDEN, FORBIDDEN,
			      FORBIDDEN, FORBIDDEN, FORBIDDEN, FORBIDDEN,
			      FORBIDDEN, FORBIDDEN, FORBIDDEN, FORBIDDEN,
			      FORBIDDEN, FORBIDDEN, FORBIDDEN, SEC_RW);

	/*
	 * The SPM fetches its firmware from DRAM, as a master of its own
	 * domain whose transactions may be non-secure. The firmware is not
	 * secret: let every master read it, but only the secure CPU write it.
	 */
	SET_ACCESS_PERMISSION(spm_fw.apc, LOCK,
			      SEC_R_NSEC_R, SEC_R_NSEC_R, SEC_R_NSEC_R,
			      SEC_R_NSEC_R, SEC_R_NSEC_R, SEC_R_NSEC_R,
			      SEC_R_NSEC_R, SEC_R_NSEC_R, SEC_R_NSEC_R,
			      SEC_R_NSEC_R, SEC_R_NSEC_R, SEC_R_NSEC_R,
			      SEC_R_NSEC_R, SEC_R_NSEC_R, SEC_R_NSEC_R,
			      SEC_RW_NSEC_R);

	/* Not fatal: BL33 still marks the window as reserved */
	if (emi_mpu_set_protection(&bl31) != 0) {
		ERROR("Cannot protect BL31 with the EMI MPU\n");
	}

	if (emi_mpu_set_protection(&spm_fw) != 0) {
		ERROR("Cannot protect the SPM firmware with the EMI MPU\n");
	}
}
