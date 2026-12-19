/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <arch_helpers.h>
#include <common/bl_common.h>
#include <drivers/arm/cci.h>
#include <lib/mmio.h>
#include <lib/utils.h>
#include <lib/xlat_tables/xlat_tables_v2.h>

#include <mcucfg.h>
#include <plat_private.h>
#include <platform_def.h>

static const int cci_map[] = {
	PLAT_MT_CCI_CLUSTER0_SL_IFACE_IX,
	PLAT_MT_CCI_CLUSTER1_SL_IFACE_IX
};

static const mmap_region_t plat_mmap[] = {
	MAP_REGION_FLAT(MTK_DEV_RNG0_BASE, MTK_DEV_RNG0_SIZE,
			MT_DEVICE | MT_RW | MT_SECURE),
	MAP_REGION_FLAT(MTK_DEV_RNG1_BASE, MTK_DEV_RNG1_SIZE,
			MT_DEVICE | MT_RW | MT_SECURE),
	MAP_REGION_FLAT(MTK_DEV_RNG2_BASE, MTK_DEV_RNG2_SIZE,
			MT_DEVICE | MT_RW | MT_SECURE),
	/* Preloader handoff, only read at cold boot */
	MAP_REGION_FLAT(MTK_PL_BOOTARG_BASE, MTK_PL_BOOTARG_SIZE,
			MT_MEMORY | MT_RO | MT_SECURE),
	/* SPM firmware, fetched from DRAM by the SPM */
	MAP_REGION_FLAT(SPM_FW_BASE, SPM_FW_SIZE,
			MT_NON_CACHEABLE | MT_RW | MT_SECURE),
	/* Device tree handed to BL33 */
	MAP_REGION_FLAT(MTK_BL33_FDT_BASE, MTK_BL33_FDT_SIZE,
			MT_MEMORY | MT_RW | MT_NS),
#if SPMC_AT_EL3
	/* FF-A memory sharing descriptors, kept by the EL3 SPMC */
	MAP_REGION_FLAT(PLAT_SPMC_SHMEM_DATASTORE_BASE,
			PLAT_SPMC_SHMEM_DATASTORE_SIZE,
			MT_MEMORY | MT_RW | MT_SECURE),
#endif
	{ 0 }
};

void plat_configure_mmu_el3(void)
{
	mmap_add_region(BL31_START, BL31_START, BL31_END - BL31_START,
			MT_MEMORY | MT_RW | MT_SECURE);
	mmap_add_region(BL_CODE_BASE, BL_CODE_BASE,
			BL_CODE_END - BL_CODE_BASE, MT_CODE | MT_SECURE);
	mmap_add_region(BL_RO_DATA_BASE, BL_RO_DATA_BASE,
			BL_RO_DATA_END - BL_RO_DATA_BASE,
			MT_RO_DATA | MT_SECURE);
#if USE_COHERENT_MEM
	mmap_add_region(BL_COHERENT_RAM_BASE, BL_COHERENT_RAM_BASE,
			BL_COHERENT_RAM_END - BL_COHERENT_RAM_BASE,
			MT_DEVICE | MT_RW | MT_SECURE);
#endif
	mmap_add(plat_mmap);
	init_xlat_tables();
	enable_mmu_el3(0);
}

unsigned int plat_get_syscnt_freq2(void)
{
	return SYS_COUNTER_FREQ_IN_TICKS;
}

void plat_mtk_cci_init(void)
{
	cci_init(PLAT_MT_CCI_BASE, cci_map, ARRAY_SIZE(cci_map));
}

void plat_mtk_cci_enable(void)
{
	cci_enable_snoop_dvm_reqs(MPIDR_AFFLVL1_VAL(read_mpidr()));
}

void plat_mtk_cci_disable(void)
{
	cci_disable_snoop_dvm_reqs(MPIDR_AFFLVL1_VAL(read_mpidr()));
}

static uintptr_t axi_config(u_register_t mpidr)
{
	return (MPIDR_AFFLVL1_VAL(mpidr) == 0U) ? MCUCFG_MP0_AXI_CONFIG :
						  MCUCFG_MP1_AXI_CONFIG;
}

/* Let the cluster accept snoops from the interconnect */
void plat_mtk_enable_scu(u_register_t mpidr)
{
	mmio_clrbits_32(axi_config(mpidr), MCUCFG_AXI_ACINACTM);
}

void plat_mtk_disable_scu(u_register_t mpidr)
{
	mmio_setbits_32(axi_config(mpidr), MCUCFG_AXI_ACINACTM);
}
