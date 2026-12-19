/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <assert.h>
#include <errno.h>
#include <string.h>

#include <arch_helpers.h>
#include <common/bl_common.h>
#include <common/debug.h>
#include <lib/spinlock.h>
#include <lib/utils.h>
#include <lib/xlat_tables/xlat_tables_v2.h>
#include <libfdt.h>
#include <plat/common/platform.h>

#include <emi_mpu.h>
#include <mtk_boot_tag.h>
#include <plat_private.h>
#include <plat_tee.h>
#include <platform_def.h>

/* Name of the BL32 image in the tee partition (preloader ATF_DRAM_IMG_NAME) */
#define MTK_BL32_IMG_NAME	"atf_dram"

/* Preloader atf_arg_t, as laid out by its AArch32 build */
#define ATF_ARG_MAGIC		U(0x4d415446)	/* "MATF" */
#define ATF_ARG_FDE_KEY		U(0x84)
#define ATF_ARG_FDE_KEY_SIZE	U(16)

/*
 * FF-A UUIDs of Trusty: the first is the one its Linux driver looks for. The
 * Trusty FF-A partition ID is the one used by Trusty's own TF-A setups.
 */
#define TRUSTY_SP_ID		U(0x8001)
static const uint32_t trusty_uuids[] = {
	0xf025ee40U, 0x4c30bca2U, 0x73a14c8cU, 0xf18a7dc5U,
	0x9120b8c5U, 0xbb48fed4U, 0x244de7b7U, 0xbe28bb6eU,
};

#define FFA_VERSION_1_2		U(0x00010002)
#define SP_MSG_DIRECT_REQ	U(0x001)	/* can receive direct requests */
#define SP_MSG_DIRECT_REQ2	U(0x200)	/* ... and FFA_MSG_SEND_DIRECT_REQ2 */
#define SP_EL_S_EL1		U(2)
#define SP_EXEC_STATE_AARCH64	U(0)

/*
 * Power management messages: Trusty saves the per-CPU state of its timer and
 * interrupt controller when a CPU powers down, and restores it on the warm
 * boot request that resumes it there.
 */
#define SP_PM_MSG_CPU_OFF		U(1 << 0)
#define SP_PM_MSG_CPU_SUSPEND		U(1 << 1)
#define SP_PM_MSG_CPU_SUSPEND_RESUME	U(1 << 2)

static entry_point_info_t bl32_ep_info;
static bool bl32_present;
static bool carveout_secure;

static uint8_t device_key[ATF_ARG_FDE_KEY_SIZE];
static bool device_key_valid;

/*
 * The root of trust from BL33. BL33 is the only normal-world software that
 * runs before the commit: it writes and commits the record right before it
 * starts the OS, whatever it boots, so the OS finds it committed and can
 * neither change nor read it.
 */
CASSERT(sizeof(struct mt6765_boot_info) == MT6765_BOOT_INFO_SIZE,
	assert_mt6765_boot_info_size);
CASSERT((MT6765_BOOT_INFO_SIZE % sizeof(uint64_t)) == 0U,
	assert_mt6765_boot_info_words);
static uint64_t boot_info[MT6765_BOOT_INFO_SIZE / sizeof(uint64_t)];
static bool boot_info_committed;
static spinlock_t boot_info_lock;

/* struct part_hdr_t of the preloader; only the first fields are needed */
struct mtk_part_hdr {
	uint32_t magic;
	uint32_t dsize;
	char name[32];
	uint32_t maddr;
	uint32_t mode;
};

#define MTK_PART_HDR_SIZE	U(512)
#define MTK_PART_MAGIC		U(0x58881688)

static bool mem_is_zero(const uint8_t *buf, size_t size)
{
	uint8_t acc = 0U;
	size_t i;

	for (i = 0U; i < size; i++) {
		acc |= buf[i];
	}

	return acc == 0U;
}

/*
 * Find the BL32 among the images the preloader loaded. It records a copy of
 * the header of each one, and only loads "atf_dram" from the tee partition,
 * at the address in that header, after checking its signature when secure
 * boot is on.
 */
static int find_bl32(const struct mtk_tee_handoff *handoff, uint32_t *size)
{
	const uintptr_t pl_end = MTK_PL_BOOTARG_BASE + MTK_PL_BOOTARG_SIZE;
	struct mtk_part_hdr hdr;
	uintptr_t list;
	uint32_t i;

	list = (uintptr_t)handoff->part_info;
	if ((handoff->part_num == 0U) || (list < MTK_PL_BOOTARG_BASE) ||
	    (list >= pl_end) ||
	    (handoff->part_num > ((pl_end - list) / MTK_PART_HDR_SIZE))) {
		return -ENOENT;
	}

	for (i = 0U; i < handoff->part_num; i++) {
		(void)memcpy(&hdr, (const void *)(list + (i * MTK_PART_HDR_SIZE)),
			     sizeof(hdr));
		hdr.name[sizeof(hdr.name) - 1U] = '\0';

		if ((hdr.magic != MTK_PART_MAGIC) ||
		    (strcmp(hdr.name, MTK_BL32_IMG_NAME) != 0)) {
			continue;
		}

		if ((hdr.maddr != MTK_BL32_BASE) || (hdr.dsize == 0U) ||
		    (hdr.dsize > MTK_BL32_TOS_SIZE)) {
			ERROR("BL32 at 0x%x (0x%x bytes) is outside its carveout\n",
			      hdr.maddr, hdr.dsize);
			return -EINVAL;
		}

		*size = hdr.dsize;
		return 0;
	}

	return -ENOENT;
}

/*
 * Take the per-device key that the preloader derives from the hardware unique
 * key (seclib_key_derive()) out of the secure SRAM, then wipe it there. This
 * is the preloader's disk-encryption (FDE) key: a stable, per-device secret
 * that Trusty's hardware key service uses as the root of its own key
 * derivation (secure storage, KeyMint, Gatekeeper). It is device-bound but
 * does not need to match any value already programmed in hardware, so it is
 * usable even though this unit's eMMC RPMB key was rotated away by the
 * bootloader unlock and secure storage is therefore file-backed.
 */
static void take_device_keys(void)
{
	uint32_t magic;
	int ret;

	ret = mmap_add_dynamic_region(MTK_TEE_ARG_BASE, MTK_TEE_ARG_BASE,
				      MTK_TEE_ARG_SIZE,
				      MT_NON_CACHEABLE | MT_RW | MT_SECURE);
	if (ret != 0) {
		ERROR("Cannot map the preloader TEE handoff (%d)\n", ret);
		return;
	}

	magic = *(volatile uint32_t *)MTK_TEE_ARG_BASE;
	if (magic == ATF_ARG_MAGIC) {
		(void)memcpy(device_key,
			     (const void *)(MTK_TEE_ARG_BASE + ATF_ARG_FDE_KEY),
			     sizeof(device_key));
		device_key_valid = !mem_is_zero(device_key, sizeof(device_key));
		zeromem((void *)(MTK_TEE_ARG_BASE + ATF_ARG_FDE_KEY),
			ATF_ARG_FDE_KEY_SIZE);
	}

	(void)mmap_remove_dynamic_region(MTK_TEE_ARG_BASE, MTK_TEE_ARG_SIZE);

	if (!device_key_valid) {
		ERROR("No device key from the preloader\n");
	}
}

/*
 * Build the FF-A partition manifest of Trusty, which the EL3 SPMC reads when
 * it sets the partition up. It sits in the carveout, outside of Trusty's
 * memory, and is only mapped by BL31 while it is written.
 */
static int create_sp_manifest(void)
{
	void *fdt = (void *)MTK_SP_MANIFEST_BASE;
	fdt32_t uuids[ARRAY_SIZE(trusty_uuids)];
	unsigned int i;
	int ret;

	ret = mmap_add_dynamic_region(MTK_SP_MANIFEST_BASE,
				      MTK_SP_MANIFEST_BASE,
				      MTK_SP_MANIFEST_SIZE,
				      MT_MEMORY | MT_RW | MT_SECURE);
	if (ret != 0) {
		return ret;
	}

	for (i = 0U; i < ARRAY_SIZE(trusty_uuids); i++) {
		uuids[i] = cpu_to_fdt32(trusty_uuids[i]);
	}

	ret = fdt_create_empty_tree(fdt, (int)MTK_SP_MANIFEST_SIZE);
	if (ret == 0) {
		ret = fdt_setprop_string(fdt, 0, "compatible",
					 "arm,ffa-manifest-1.0");
	}
	if (ret == 0) {
		ret = fdt_setprop_u32(fdt, 0, "ffa-version", FFA_VERSION_1_2);
	}
	if (ret == 0) {
		ret = fdt_setprop_u32(fdt, 0, "id", TRUSTY_SP_ID);
	}
	if (ret == 0) {
		ret = fdt_setprop(fdt, 0, "uuid", uuids, sizeof(uuids));
	}
	if (ret == 0) {
		ret = fdt_setprop_u32(fdt, 0, "messaging-method",
				      SP_MSG_DIRECT_REQ | SP_MSG_DIRECT_REQ2);
	}
	if (ret == 0) {
		ret = fdt_setprop_u32(fdt, 0, "exception-level", SP_EL_S_EL1);
	}
	if (ret == 0) {
		ret = fdt_setprop_u32(fdt, 0, "execution-state",
				      SP_EXEC_STATE_AARCH64);
	}
	if (ret == 0) {
		ret = fdt_setprop_u32(fdt, 0, "execution-ctx-count",
				      PLATFORM_CORE_COUNT);
	}
	if (ret == 0) {
		ret = fdt_setprop_u32(fdt, 0, "power-management-messages",
				      SP_PM_MSG_CPU_OFF |
				      SP_PM_MSG_CPU_SUSPEND |
				      SP_PM_MSG_CPU_SUSPEND_RESUME);
	}
	if (ret == 0) {
		ret = fdt_pack(fdt);
	}

	flush_dcache_range(MTK_SP_MANIFEST_BASE, MTK_SP_MANIFEST_SIZE);
	(void)mmap_remove_dynamic_region(MTK_SP_MANIFEST_BASE,
					 MTK_SP_MANIFEST_SIZE);

	return ret;
}

/* Keep the carveout from the normal world and from every other master */
static int protect_bl32(void)
{
	struct emi_region_info_t bl32 = {
		.start = MTK_BL32_BASE,
		.end = MTK_BL32_BASE + MTK_BL32_SIZE - 1U,
		.region = EMI_MPU_REGION_BL32,
	};

	SET_ACCESS_PERMISSION(bl32.apc, LOCK,
			      FORBIDDEN, FORBIDDEN, FORBIDDEN, FORBIDDEN,
			      FORBIDDEN, FORBIDDEN, FORBIDDEN, FORBIDDEN,
			      FORBIDDEN, FORBIDDEN, FORBIDDEN, FORBIDDEN,
			      FORBIDDEN, FORBIDDEN, FORBIDDEN, SEC_RW);

	return emi_mpu_set_protection(&bl32);
}

int mt6765_tee_setup(const struct mtk_tee_handoff *handoff)
{
	uint32_t size;
	int ret;

	/* The key must not stay in the SRAM, Trusty or not */
	take_device_keys();

	/*
	 * The carveout also holds the SPMC datastore, which the normal world
	 * can fill through FF-A even without a BL32: secure it first, and
	 * leave both unused if it cannot be.
	 */
	if (!mt6765_mblock_is_free(handoff->mem_tag, handoff->mem_tag_size,
				   MTK_BL32_BASE, MTK_BL32_SIZE)) {
		ERROR("The BL32 carveout is not free DRAM\n");
		return -EINVAL;
	}

	ret = protect_bl32();
	if (ret != 0) {
		ERROR("Cannot protect the BL32 carveout\n");
		return ret;
	}
	carveout_secure = true;

	ret = find_bl32(handoff, &size);
	if (ret == -ENOENT) {
		NOTICE("No BL32 in the tee partition\n");
		return 0;
	}
	if (ret != 0) {
		return ret;
	}

	ret = create_sp_manifest();
	if (ret != 0) {
		ERROR("Cannot create the BL32 partition manifest (%d)\n", ret);
		return ret;
	}

	SET_PARAM_HEAD(&bl32_ep_info, PARAM_EP, VERSION_1, 0);
	SET_SECURITY_STATE(bl32_ep_info.h.attr, SECURE);
	bl32_ep_info.pc = MTK_BL32_BASE;
	bl32_ep_info.args.arg0 = MTK_SP_MANIFEST_BASE;
	bl32_present = true;

	INFO("BL32: 0x%x bytes at 0x%x\n", size, MTK_BL32_BASE);

	return 0;
}

bool mt6765_tee_carveout_secure(void)
{
	return carveout_secure;
}

bool mt6765_tee_present(void)
{
	return bl32_present;
}

entry_point_info_t *mt6765_tee_ep_info(void)
{
	return bl32_present ? &bl32_ep_info : NULL;
}

int mt6765_tee_get_key(uint32_t id, uint32_t offset,
		       uint64_t part[MT6765_TEE_KEY_PART_WORDS])
{
	const uint8_t *src;
	size_t size, len;

	switch (id) {
	case MT6765_TEE_KEY_DEVICE:
		if (!device_key_valid) {
			return -ENOENT;
		}
		src = device_key;
		size = sizeof(device_key);
		break;
	default:
		return -EINVAL;
	}

	if ((offset >= size) || ((offset % sizeof(part[0])) != 0U)) {
		return -EINVAL;
	}

	len = MIN(size - offset,
		  MT6765_TEE_KEY_PART_WORDS * sizeof(part[0]));
	zeromem(part, MT6765_TEE_KEY_PART_WORDS * sizeof(part[0]));
	(void)memcpy(part, src + offset, len);

	return (int)size;
}

/* Copy up to MT6765_TEE_KEY_PART_WORDS words between a record and x1 - x3 */
static int part_words(size_t size, uint32_t offset, size_t *words)
{
	if ((offset >= size) || ((offset % sizeof(uint64_t)) != 0U)) {
		return -EINVAL;
	}

	*words = MIN((size - offset) / sizeof(uint64_t),
		     (size_t)MT6765_TEE_KEY_PART_WORDS);

	return 0;
}

int mt6765_boot_info_set(uint32_t offset,
			 const uint64_t part[MT6765_TEE_KEY_PART_WORDS])
{
	size_t i, n;
	int ret;

	ret = part_words(sizeof(boot_info), offset, &n);
	if (ret != 0) {
		return ret;
	}

	spin_lock(&boot_info_lock);
	if (boot_info_committed) {
		ret = -EPERM;
	} else {
		for (i = 0U; i < n; i++) {
			boot_info[(offset / sizeof(uint64_t)) + i] = part[i];
		}
	}
	spin_unlock(&boot_info_lock);

	return ret;
}

int mt6765_boot_info_commit(uint32_t size)
{
	struct mt6765_boot_info info;
	int ret = 0;

	if (size != sizeof(info)) {
		return -EINVAL;
	}

	spin_lock(&boot_info_lock);
	if (boot_info_committed) {
		ret = -EPERM;
		goto out;
	}

	(void)memcpy(&info, boot_info, sizeof(info));
	if ((info.version != MT6765_BOOT_INFO_VERSION) ||
	    (info.verified_boot_state > MT6765_BOOT_STATE_FAILED) ||
	    (info.device_locked > 1U)) {
		ret = -EINVAL;
		goto out;
	}

	boot_info_committed = true;
	INFO("boot info: state %u, %slocked, boot patch level %u\n",
	     info.verified_boot_state, (info.device_locked != 0U) ? "" : "un",
	     info.boot_patchlevel);
out:
	spin_unlock(&boot_info_lock);

	return ret;
}

int mt6765_tee_get_boot_info(uint32_t offset,
			     uint64_t part[MT6765_TEE_KEY_PART_WORDS])
{
	size_t i, n;
	int ret;

	ret = part_words(sizeof(boot_info), offset, &n);
	if (ret != 0) {
		return ret;
	}

	zeromem(part, MT6765_TEE_KEY_PART_WORDS * sizeof(part[0]));
	spin_lock(&boot_info_lock);
	if (!boot_info_committed) {
		ret = -EAGAIN;
	} else {
		for (i = 0U; i < n; i++) {
			part[i] = boot_info[(offset / sizeof(uint64_t)) + i];
		}
		ret = (int)sizeof(boot_info);
	}
	spin_unlock(&boot_info_lock);

	return ret;
}

/* Trusty does not use the FF-A boot protocol: x0 is the size of its memory */
void plat_spmc_set_boot_info(entry_point_info_t *ep_info)
{
	ep_info->args.arg0 = MTK_BL32_TOS_SIZE;
}
