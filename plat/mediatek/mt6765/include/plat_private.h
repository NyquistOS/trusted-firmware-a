/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef PLAT_PRIVATE_H
#define PLAT_PRIVATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <arch_helpers.h>

void plat_configure_mmu_el3(void);

void plat_mtk_cci_init(void);
void plat_mtk_cci_enable(void);
void plat_mtk_cci_disable(void);

void plat_mtk_enable_scu(u_register_t mpidr);
void plat_mtk_disable_scu(u_register_t mpidr);

void mt_timer_init(void);
void mt6765_mcusys_init(void);

int plat_mtk_cluster_pwr_off(unsigned int cluster);
int plat_mtk_cpu_wait_pwr_off(unsigned int cpu_idx);

/* What the preloader handed over that is passed on in the BL33 device tree */
struct mt6765_bl33_dt_info {
	const void *mem_tag;		/* BOOT_TAG_MEM payload */
	size_t mem_tag_size;
	bool has_boot_mode;
	uint32_t boot_mode;		/* BOOT_TAG_BOOT_MODE */
	bool has_boot_reason;
	uint32_t boot_reason;		/* BOOT_TAG_BOOT_REASON */
	uint64_t log_base;		/* BL31 log buffer, if size is not 0 */
	uint64_t log_size;
	bool has_bl32;			/* reserve the BL32 carveout */
};

int mt6765_mblock_find(const void *mem_tag, size_t mem_tag_size,
		       const char *name, uint64_t *base, uint64_t *size);
bool mt6765_mblock_is_free(const void *mem_tag, size_t mem_tag_size,
			   uint64_t base, uint64_t size);

int mt6765_bl33_fdt_create(void *fdt, size_t size,
			   const struct mt6765_bl33_dt_info *info);

#endif /* PLAT_PRIVATE_H */
