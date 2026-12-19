/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <common/debug.h>
#include <plat/common/platform.h>
#include <services/el3_spmc_ffa_memory.h>

#include <plat_tee.h>
#include <platform_def.h>

#define FFA_PAGE_SIZE	U(0x1000)

static bool overlaps(uint64_t base, uint64_t size, uint64_t r_base,
		     uint64_t r_size)
{
	return (base < (r_base + r_size)) && (r_base < (base + size));
}

/*
 * Memory the normal world may hand to Trusty: DRAM, outside of everything
 * that only the secure world may touch.
 */
static bool is_ns_dram(uint64_t base, uint64_t size)
{
	if ((size == 0U) || (base < DRAM_BASE) || (base > DRAM_END) ||
	    (size > (DRAM_END - base))) {
		return false;
	}

	return !overlaps(base, size, TZRAM_BASE, TZRAM_SIZE) &&
	       !overlaps(base, size, MTK_BL32_BASE, MTK_BL32_SIZE);
}

int plat_spmc_shmem_datastore_get(uint8_t **datastore, size_t *size)
{
	if (!mt6765_tee_carveout_secure()) {
		return -ENOMEM;
	}

	*datastore = (uint8_t *)PLAT_SPMC_SHMEM_DATASTORE_BASE;
	*size = PLAT_SPMC_SHMEM_DATASTORE_SIZE;

	return 0;
}

/*
 * Refuse a share, lend or donation of anything but normal-world DRAM. The
 * SPMC has already checked the layout of the descriptor and converted it to
 * the FF-A v1.1 format.
 */
int plat_spmc_shmem_begin(struct ffa_mtd *desc)
{
	const uint8_t *base = (const uint8_t *)desc;
	uint32_t i, j;

	for (i = 0U; i < desc->emad_count; i++) {
		const struct ffa_emad_v1_0 *emad = (const void *)
			(base + desc->emad_offset + (i * desc->emad_size));
		const struct ffa_comp_mrd *comp = (const void *)
			(base + emad->comp_mrd_offset);

		for (j = 0U; j < comp->address_range_count; j++) {
			const struct ffa_cons_mrd *range =
				&comp->address_range_array[j];

			if (!is_ns_dram(range->address,
					(uint64_t)range->page_count *
					FFA_PAGE_SIZE)) {
				WARN("FF-A: refusing to share 0x%llx (%u pages)\n",
				     (unsigned long long)range->address,
				     range->page_count);
				return -EPERM;
			}
		}
	}

	return 0;
}

int plat_spmc_shmem_reclaim(struct ffa_mtd *desc)
{
	(void)desc;

	return 0;
}

static bool is_tos_mem(uint64_t base, uint64_t size)
{
	return (size != 0U) && (base >= MTK_BL32_BASE) &&
	       (base < (MTK_BL32_BASE + MTK_BL32_TOS_SIZE)) &&
	       (size <= (MTK_BL32_BASE + MTK_BL32_TOS_SIZE - base));
}

/*
 * The normal world maps its buffers in its DRAM, Trusty in its own memory.
 * The SPMC maps each with the security state of the caller.
 */
bool plat_spmc_rxtx_validate(uintptr_t rx_address, uintptr_t tx_address,
			     size_t buffer_size)
{
	return (is_ns_dram(rx_address, buffer_size) &&
		is_ns_dram(tx_address, buffer_size)) ||
	       (is_tos_mem(rx_address, buffer_size) &&
		is_tos_mem(tx_address, buffer_size));
}

/* No group 0 interrupt is in use */
int plat_spmd_handle_group0_interrupt(uint32_t intid)
{
	(void)intid;

	return -1;
}
