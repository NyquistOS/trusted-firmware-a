/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <arch_helpers.h>
#include <common/debug.h>
#include <common/fdt_fixup.h>
#include <libfdt.h>

#include <mtk_boot_tag.h>
#include <plat_private.h>
#include <platform_def.h>

/*
 * The boot tag payload is only guaranteed to be 4-byte aligned, so every
 * field is copied out instead of being accessed in place.
 */
#define MEM_TAG_READ(dst, tag, member)					\
	(void)memcpy(&(dst), (const uint8_t *)(tag) +			\
		     offsetof(struct mtk_boot_tag_mem, member), sizeof(dst))

#define FDT_NODE_NAME_MAX	32	/* 31 characters + NUL */

static bool ranges_overlap(uint64_t a, uint64_t a_size, uint64_t b,
			   uint64_t b_size)
{
	return (a < (b + b_size)) && (b < (a + a_size));
}

static bool range_within(uint64_t a, uint64_t a_size, uint64_t b,
			 uint64_t b_size)
{
	return (a >= b) && ((a + a_size) <= (b + b_size));
}

static void reg_cells(uint32_t *cells, uint64_t base, uint64_t size)
{
	cells[0] = cpu_to_fdt32((uint32_t)(base >> 32));
	cells[1] = cpu_to_fdt32((uint32_t)base);
	cells[2] = cpu_to_fdt32((uint32_t)(size >> 32));
	cells[3] = cpu_to_fdt32((uint32_t)size);
}

/* Turn a preloader reservation name into a valid node name */
static void node_name(char *buf, const char *name, uint64_t start)
{
	char base[FDT_NODE_NAME_MAX];
	unsigned int i;

	for (i = 0U; (i < (sizeof(base) - 1U)) && (name[i] != '\0'); i++) {
		char c = name[i];

		if (((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) ||
		    ((c >= '0') && (c <= '9')) || (c == ',') || (c == '.') ||
		    (c == '_') || (c == '+') || (c == '-')) {
			base[i] = c;
		} else {
			base[i] = '-';
		}
	}
	base[i] = '\0';

	(void)snprintf(buf, MTK_MBLOCK_NAME_SIZE, "%s@%llx",
		       (i == 0U) ? "reserved" : base,
		       (unsigned long long)start);
}

static int add_memory(void *fdt, const void *tag)
{
	uint32_t reg[MTK_MAX_DRAM_RANKS * 4U];
	struct mtk_dram_info dram;
	uint64_t first = UINT64_MAX;
	unsigned int i, n = 0U;
	char name[MTK_MBLOCK_NAME_SIZE];
	int offs;

	MEM_TAG_READ(dram, tag, orig_dram_info);
	if ((dram.rank_num == 0U) || (dram.rank_num > MTK_MAX_DRAM_RANKS)) {
		ERROR("Invalid DRAM rank count %u\n", dram.rank_num);
		return -1;
	}

	for (i = 0U; i < dram.rank_num; i++) {
		if (dram.rank_info[i].size == 0U) {
			continue;
		}
		reg_cells(&reg[n * 4U], dram.rank_info[i].start,
			  dram.rank_info[i].size);
		if (dram.rank_info[i].start < first) {
			first = dram.rank_info[i].start;
		}
		n++;
	}

	if (n == 0U) {
		return -1;
	}

	(void)snprintf(name, sizeof(name), "memory@%llx",
		       (unsigned long long)first);
	offs = fdt_add_subnode(fdt, 0, name);
	if (offs < 0) {
		return offs;
	}

	if ((fdt_setprop_string(fdt, offs, "device_type", "memory") != 0) ||
	    (fdt_setprop(fdt, offs, "reg", reg, n * 4U * sizeof(reg[0])) !=
	     0)) {
		return -1;
	}

	return 0;
}

static bool in_dram(const void *tag, uint64_t base, uint64_t size)
{
	struct mtk_dram_info dram;
	unsigned int i;

	MEM_TAG_READ(dram, tag, orig_dram_info);
	for (i = 0U; (i < dram.rank_num) && (i < MTK_MAX_DRAM_RANKS); i++) {
		if (range_within(base, size, dram.rank_info[i].start,
				 dram.rank_info[i].size)) {
			return true;
		}
	}

	return false;
}

/* Validate the mblock header and return the number of reservations */
static int mblock_reserved_num(const void *tag)
{
	uint32_t magic, version, num;

	MEM_TAG_READ(magic, tag, mblock_info.mblock_magic);
	MEM_TAG_READ(version, tag, mblock_info.mblock_version);
	MEM_TAG_READ(num, tag, mblock_info.reserved_num);
	if ((magic != MTK_MBLOCK_MAGIC) || (version != MTK_MBLOCK_VERSION) ||
	    (num > MTK_MBLOCK_RESERVED_NUM_MAX)) {
		ERROR("Unknown mblock format (0x%x v%u, %u entries)\n",
		      magic, version, num);
		return -1;
	}

	return (int)num;
}

static void mblock_reserved_read(const void *tag, unsigned int i,
				 struct mtk_mblock_reserved *res)
{
	const uint8_t *res_list = (const uint8_t *)tag +
		offsetof(struct mtk_boot_tag_mem, mblock_info.reserved);

	(void)memcpy(res, res_list + (i * sizeof(*res)), sizeof(*res));
	res->name[sizeof(res->name) - 1U] = '\0';
}

/* Find the preloader reservation called name */
int mt6765_mblock_find(const void *mem_tag, size_t mem_tag_size,
		       const char *name, uint64_t *base, uint64_t *size)
{
	struct mtk_mblock_reserved res;
	int num, i;

	if (mem_tag_size < sizeof(struct mtk_boot_tag_mem)) {
		return -1;
	}

	num = mblock_reserved_num(mem_tag);
	for (i = 0; i < num; i++) {
		mblock_reserved_read(mem_tag, (unsigned int)i, &res);
		if ((res.size != 0U) && (strcmp(res.name, name) == 0) &&
		    in_dram(mem_tag, res.start, res.size)) {
			*base = res.start;
			*size = res.size;
			return 0;
		}
	}

	return -1;
}

/*
 * Check that [base, base + size) is DRAM that the preloader did not reserve
 * for anything.
 */
bool mt6765_mblock_is_free(const void *mem_tag, size_t mem_tag_size,
			   uint64_t base, uint64_t size)
{
	struct mtk_mblock_reserved res;
	int num, i;

	if ((mem_tag_size < sizeof(struct mtk_boot_tag_mem)) ||
	    !in_dram(mem_tag, base, size)) {
		return false;
	}

	num = mblock_reserved_num(mem_tag);
	if (num < 0) {
		return false;
	}

	for (i = 0; i < num; i++) {
		mblock_reserved_read(mem_tag, (unsigned int)i, &res);
		if ((res.size != 0U) &&
		    ranges_overlap(res.start, res.size, base, size)) {
			ERROR("0x%llx - 0x%llx overlaps reservation %s\n",
			      (unsigned long long)base,
			      (unsigned long long)(base + size - 1U), res.name);
			return false;
		}
	}

	return true;
}

static int add_reserved_memory(void *fdt,
			       const struct mt6765_bl33_dt_info *info)
{
	const void *tag = info->mem_tag;
	char name[MTK_MBLOCK_NAME_SIZE];
	uint32_t reg[4];
	int parent, offs, num, i;

	num = mblock_reserved_num(tag);
	if (num < 0) {
		return -1;
	}

	parent = fdt_add_subnode(fdt, 0, "reserved-memory");
	if ((parent < 0) ||
	    (fdt_setprop_u32(fdt, parent, "#address-cells", 2U) != 0) ||
	    (fdt_setprop_u32(fdt, parent, "#size-cells", 2U) != 0) ||
	    (fdt_setprop_empty(fdt, parent, "ranges") != 0)) {
		return -1;
	}

	for (i = 0; i < num; i++) {
		struct mtk_mblock_reserved res;

		mblock_reserved_read(tag, (unsigned int)i, &res);

		if (res.size == 0U) {
			continue;
		}

		/* BL33 must not start if its device tree is in a reservation */
		if (ranges_overlap(res.start, res.size, MTK_BL33_FDT_BASE,
				   MTK_BL33_FDT_SIZE)) {
			ERROR("BL33 FDT overlaps reservation %s\n", res.name);
			return -1;
		}

		node_name(name, res.name, res.start);
		offs = fdt_add_subnode(fdt, parent, name);
		if (offs == -FDT_ERR_EXISTS) {
			continue;
		}
		if (offs < 0) {
			return offs;
		}

		reg_cells(reg, res.start, res.size);
		if (fdt_setprop(fdt, offs, "reg", reg, sizeof(reg)) != 0) {
			return -1;
		}

		if (res.mapping == MTK_MBLOCK_NO_MAP) {
			if (fdt_setprop_empty(fdt, offs, "no-map") != 0) {
				return -1;
			}
		} else if (res.mapping == MTK_MBLOCK_REUSABLE) {
			if (fdt_setprop_empty(fdt, offs, "reusable") != 0) {
				return -1;
			}
		} else {
			/* MTK_MBLOCK_MAP: a plain reservation */
		}

		/* Let the OS find the BL31 log buffer */
		if ((info->log_size != 0U) && (res.start == info->log_base) &&
		    (fdt_setprop_string(fdt, offs, "compatible",
					"mediatek,atf-log-reserved") != 0)) {
			return -1;
		}
	}

	/* The preloader always reserves this window, but do not rely on it */
	if (fdt_add_reserved_memory(fdt, "atf-reserved", TZRAM_BASE,
				    TZRAM_SIZE) != 0) {
		return -1;
	}

	/* Trusty and the SPMC state: secure-only, the EMI MPU blocks it */
	if (info->has_bl32 &&
	    (fdt_add_reserved_memory(fdt, "trusty", MTK_BL32_BASE,
				     MTK_BL32_SIZE) != 0)) {
		return -1;
	}

	return 0;
}

/* Pass on the preloader's boot mode and boot reason, as raw values */
static int add_chosen(void *fdt, const struct mt6765_bl33_dt_info *info)
{
	int offs;

	if (!info->has_boot_mode && !info->has_boot_reason) {
		return 0;
	}

	offs = fdt_add_subnode(fdt, 0, "chosen");
	if (offs < 0) {
		return offs;
	}

	if (info->has_boot_mode &&
	    (fdt_setprop_u32(fdt, offs, "mediatek,boot-mode",
			     info->boot_mode) != 0)) {
		return -1;
	}

	if (info->has_boot_reason &&
	    (fdt_setprop_u32(fdt, offs, "mediatek,boot-reason",
			     info->boot_reason) != 0)) {
		return -1;
	}

	return 0;
}

/*
 * Build the device tree handed to BL33 from the preloader's boot tags:
 * /memory from the DRAM ranks, /reserved-memory from the mblock reservations,
 * /chosen with the boot mode and reason, and a /psci node.
 */
int mt6765_bl33_fdt_create(void *fdt, size_t size,
			   const struct mt6765_bl33_dt_info *info)
{
	const void *mem_tag = info->mem_tag;
	int ret;

	if (info->mem_tag_size < sizeof(struct mtk_boot_tag_mem)) {
		ERROR("BOOT_TAG_MEM too short (%zu bytes)\n",
		      info->mem_tag_size);
		return -1;
	}

	if (!in_dram(mem_tag, (uintptr_t)fdt, size)) {
		ERROR("BL33 FDT is outside DRAM\n");
		return -1;
	}

	ret = fdt_create_empty_tree(fdt, (int)size);
	if (ret != 0) {
		return ret;
	}

	if ((fdt_setprop_u32(fdt, 0, "#address-cells", 2U) != 0) ||
	    (fdt_setprop_u32(fdt, 0, "#size-cells", 2U) != 0)) {
		return -1;
	}

	ret = add_memory(fdt, mem_tag);
	if (ret == 0) {
		ret = add_reserved_memory(fdt, info);
	}
	if (ret == 0) {
		ret = add_chosen(fdt, info);
	}
	if (ret == 0) {
		ret = dt_add_psci_node(fdt);
	}
	if (ret == 0) {
		ret = fdt_pack(fdt);
	}
	if (ret != 0) {
		return ret;
	}

	/* BL33 starts with its MMU and caches off */
	flush_dcache_range((uintptr_t)fdt, fdt_totalsize(fdt));

	return 0;
}
