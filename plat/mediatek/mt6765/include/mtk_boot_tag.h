/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef MTK_BOOT_TAG_H
#define MTK_BOOT_TAG_H

#include <stdint.h>

#include <lib/cassert.h>

/*
 * Data handed over by the stock MT6765 preloader. The preloader is an AArch32
 * program; all the structures below have the same layout with the AAPCS32
 * and AAPCS64 natural alignment rules, which the CASSERTs pin down.
 */

/* Pointed to by x0 at BL31 entry */
struct mtk_bl_param {
	uint64_t bootarg_loc;		/* boot tag list */
	uint64_t bootarg_size;
	uint64_t bl33_start_addr;	/* LK/BL33, or GenieZone when loaded */
	uint64_t tee_info_addr;
};

/* Tag list: header + payload, terminated by a header with size 0 */
struct mtk_boot_tag_header {
	uint32_t size;			/* in 32-bit words, header included */
	uint32_t tag;
};

#define MTK_BOOT_TAG_BOOT_REASON	U(0x88610001)
#define MTK_BOOT_TAG_BOOT_MODE		U(0x88610002)
#define MTK_BOOT_TAG_MEM		U(0x88610005)
#define MTK_BOOT_TAG_PART_NUM		U(0x8861000a)
#define MTK_BOOT_TAG_PART_INFO		U(0x8861000b)
#define MTK_BOOT_TAG_EMI_INFO		U(0x88610020)
#define MTK_BOOT_TAG_GZ_INFO		U(0x88610023)

#define MTK_MBLOCK_NUM_MAX		128
#define MTK_MBLOCK_RESERVED_NUM_MAX	128
#define MTK_MBLOCK_NAME_SIZE		128
#define MTK_MBLOCK_MAGIC		U(0x99999999)
#define MTK_MBLOCK_VERSION		U(2)

#define MTK_MBLOCK_NO_MAP		U(0)
#define MTK_MBLOCK_MAP			U(1)
#define MTK_MBLOCK_REUSABLE		U(2)

#define MTK_MAX_DRAM_RANKS		4

struct mtk_mem_desc {
	uint64_t start;
	uint64_t size;
};

struct mtk_mblock {
	uint64_t start;
	uint64_t size;
	uint32_t rank;
};

struct mtk_mblock_reserved {
	uint64_t start;
	uint64_t size;
	uint32_t mapping;
	char name[MTK_MBLOCK_NAME_SIZE];
};

struct mtk_mblock_info {
	uint32_t mblock_num;
	struct mtk_mblock mblock[MTK_MBLOCK_NUM_MAX];
	uint32_t mblock_magic;
	uint32_t mblock_version;
	uint32_t reserved_num;
	struct mtk_mblock_reserved reserved[MTK_MBLOCK_RESERVED_NUM_MAX];
};

struct mtk_dram_info {
	uint32_t rank_num;
	struct mtk_mem_desc rank_info[MTK_MAX_DRAM_RANKS];
};

struct mtk_boot_tag_mem {
	uint32_t dram_rank_num;
	uint64_t dram_rank_size[MTK_MAX_DRAM_RANKS];
	struct mtk_mblock_info mblock_info;
	struct mtk_dram_info orig_dram_info;
	struct mtk_mem_desc lca_reserved_mem;
	struct mtk_mem_desc tee_reserved_mem;
};

struct mtk_boot_tag_gz_info {
	uint32_t gz_configs;
	uint32_t lk_addr;
	uint32_t build_variant;
};

/* Start of BOOT_TAG_EMI_INFO, as built with MTK_EMI_COMMON */
struct mtk_boot_tag_emi_info {
	uint8_t dram_type;
	uint8_t support_ch_cnt;
	uint8_t ch_cnt;
	uint8_t rk_cnt;
	uint16_t mr_cnt;
	uint16_t freq_cnt;
	uint64_t rk_size[2];
	uint32_t freq_step[3];		/* DRAM data rates, in Mbps */
};

/* Offsets of the preloader's AArch32 build of these structures */
CASSERT(__builtin_offsetof(struct mtk_boot_tag_mem, mblock_info) == 0x28,
	assert_mtk_boot_tag_mem_mblock_info);
CASSERT(__builtin_offsetof(struct mtk_mblock_info, reserved_num) == 0xc10,
	assert_mtk_mblock_info_reserved_num);
CASSERT(__builtin_offsetof(struct mtk_mblock_info, reserved) == 0xc18,
	assert_mtk_mblock_info_reserved);
CASSERT(sizeof(struct mtk_mblock_reserved) == 0x98,
	assert_mtk_mblock_reserved_size);
CASSERT(__builtin_offsetof(struct mtk_boot_tag_mem, orig_dram_info) == 0x5840,
	assert_mtk_boot_tag_mem_orig_dram_info);
CASSERT(sizeof(struct mtk_boot_tag_mem) == 0x58a8,
	assert_mtk_boot_tag_mem_size);
CASSERT(__builtin_offsetof(struct mtk_boot_tag_emi_info, freq_step) == 0x18,
	assert_mtk_boot_tag_emi_info_freq_step);

#endif /* MTK_BOOT_TAG_H */
