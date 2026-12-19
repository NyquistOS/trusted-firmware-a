/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef PLAT_TEE_H
#define PLAT_TEE_H

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <common/bl_common.h>

/* Keys returned by MT6765_SIP_TEE_GET_KEY */
#define MT6765_TEE_KEY_DEVICE		U(0)	/* 16 bytes */

/* Key bytes returned per call, in x1 - x3 */
#define MT6765_TEE_KEY_PART_WORDS	U(3)

/*
 * Root of trust handed from BL33 to Trusty's KeyMint (see
 * MT6765_SIP_BOOT_INFO_SET), the fields of the KeyMint RootOfTrust.
 */
#define MT6765_BOOT_INFO_VERSION	U(1)

#define MT6765_BOOT_STATE_VERIFIED	U(0)	/* green */
#define MT6765_BOOT_STATE_SELF_SIGNED	U(1)	/* yellow */
#define MT6765_BOOT_STATE_UNVERIFIED	U(2)	/* orange */
#define MT6765_BOOT_STATE_FAILED	U(3)	/* red */

struct mt6765_boot_info {
	uint32_t version;		/* MT6765_BOOT_INFO_VERSION */
	uint32_t verified_boot_state;	/* MT6765_BOOT_STATE_* */
	uint32_t device_locked;		/* 0 or 1 */
	uint32_t boot_patchlevel;	/* YYYYMMDD, 0 if not known */
	uint8_t verified_boot_key[32];	/* SHA-256 of the vbmeta key */
	uint8_t verified_boot_hash[32];	/* SHA-256 of all vbmeta images */
};

#define MT6765_BOOT_INFO_SIZE		U(80)

/* What BL31 needs from the preloader handoff to start a BL32 */
struct mtk_tee_handoff {
	uint32_t part_num;		/* BOOT_TAG_PART_NUM */
	uint32_t part_info;		/* BOOT_TAG_PART_INFO: part_hdr_t[] */
	const void *mem_tag;		/* BOOT_TAG_MEM */
	size_t mem_tag_size;
};

#if SPMC_AT_EL3
int mt6765_tee_setup(const struct mtk_tee_handoff *handoff);
bool mt6765_tee_present(void);
bool mt6765_tee_carveout_secure(void);
entry_point_info_t *mt6765_tee_ep_info(void);
int mt6765_tee_get_key(uint32_t id, uint32_t offset,
		       uint64_t part[MT6765_TEE_KEY_PART_WORDS]);
int mt6765_boot_info_set(uint32_t offset,
			 const uint64_t part[MT6765_TEE_KEY_PART_WORDS]);
int mt6765_boot_info_commit(uint32_t size);
int mt6765_tee_get_boot_info(uint32_t offset,
			     uint64_t part[MT6765_TEE_KEY_PART_WORDS]);
#else
static inline int mt6765_tee_setup(const struct mtk_tee_handoff *handoff)
{
	return 0;
}

static inline bool mt6765_tee_present(void)
{
	return false;
}

static inline bool mt6765_tee_carveout_secure(void)
{
	return false;
}

static inline entry_point_info_t *mt6765_tee_ep_info(void)
{
	return NULL;
}

static inline int mt6765_tee_get_key(uint32_t id, uint32_t offset,
				     uint64_t part[MT6765_TEE_KEY_PART_WORDS])
{
	return -1;
}

static inline int mt6765_boot_info_set(uint32_t offset,
				       const uint64_t part[MT6765_TEE_KEY_PART_WORDS])
{
	return -ENOTSUP;
}

static inline int mt6765_boot_info_commit(uint32_t size)
{
	return -ENOTSUP;
}

static inline int mt6765_tee_get_boot_info(uint32_t offset,
					   uint64_t part[MT6765_TEE_KEY_PART_WORDS])
{
	return -ENOTSUP;
}
#endif

#endif /* PLAT_TEE_H */
