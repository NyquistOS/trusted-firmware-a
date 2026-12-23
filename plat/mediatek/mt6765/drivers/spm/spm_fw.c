/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * Firmware of the SPM's microcontroller, the PCM.
 *
 * The "spmfw" partition holds one PCM program per DRAM type and speed. BL33
 * reads the partition and hands its payload over, once, before it starts the
 * OS. BL31 picks the program for the DRAM of this unit, copies it to memory
 * that only the secure world can write, checks the copy and starts the PCM.
 */

#include <assert.h>
#include <errno.h>
#include <string.h>

#include <arch_helpers.h>
#include <common/debug.h>
#include <lib/cassert.h>
#include <lib/spinlock.h>
#include <lib/xlat_tables/xlat_tables_v2.h>

#include <platform_def.h>
#include <spm.h>
#include <spm_fw.h>

/* The payload is a list of images, each behind a header, without padding */
#define IMAGE_MAGIC			U(0x53504d32)	/* "2MPS" */

struct image_header {
	uint32_t magic;
	uint32_t size;			/* of what follows the header */
	char name[58];
} __packed;

CASSERT(sizeof(struct image_header) == U(66), assert_spm_image_header_size);

/*
 * An image is a 16-bit count of words, that many words of PCM code, this
 * trailer and a version string.
 */
struct image_trailer {
	uint16_t fetch_words;		/* words that the PCM fetches */
	uint8_t session;
	uint8_t replace;
	uint16_t second_part;
	uint16_t reserved;
	uint32_t vectors[SPM_FW_VECTORS];
} __packed;

CASSERT(sizeof(struct image_trailer) == U(72), assert_spm_image_trailer_size);

#define PAYLOAD_MAX_SIZE		U(0x10000)

/*
 * The programs. Their order is an interface: the OS learns the DRAM type from
 * the index (VCOREFS_CONTROL).
 */
static const struct {
	uint32_t dram_type;
	uint32_t data_rate;		/* Mbps, 0 for any */
	const char *name;
} programs[] = {
	{ SPM_DRAM_TYPE_LPDDR4, 3200U, "pcm_allinone_lp4_term_3200.bin" },
	{ SPM_DRAM_TYPE_LPDDR4X, 3200U, "pcm_allinone_lp4_3200.bin" },
	{ SPM_DRAM_TYPE_LPDDR3, 0U, "pcm_allinone_lp3_1866.bin" },
	{ SPM_DRAM_TYPE_LPDDR4, 2400U, "pcm_allinone_lp4_term_2400.bin" },
	{ SPM_DRAM_TYPE_LPDDR4X, 2400U, "pcm_allinone_lp4_2400.bin" },
};

static int program = -1;

static spinlock_t window_lock;
static bool window_closed;

void spm_fw_select(uint32_t dram_type, uint32_t data_rate)
{
	unsigned int i;

	for (i = 0U; i < ARRAY_SIZE(programs); i++) {
		if ((programs[i].dram_type == dram_type) &&
		    ((programs[i].data_rate == 0U) ||
		     (programs[i].data_rate == data_rate))) {
			program = (int)i;
			return;
		}
	}

	WARN("SPM: no firmware for DRAM type %u at %u Mbps\n", dram_type,
	     data_rate);
}

int spm_fw_index(void)
{
	return program;
}

uint32_t spm_fw_dram_type(void)
{
	assert(program >= 0);

	return programs[program].dram_type;
}

/*
 * Find an image by name: its offset and size go to "image" and "image_size".
 * The list ends at the first block that is not an image.
 */
static int find_image(const uint8_t *payload, size_t size, const char *name,
		      size_t *image, size_t *image_size)
{
	struct image_header header;
	size_t pos = 0U;

	while ((size - pos) >= sizeof(header)) {
		(void)memcpy(&header, payload + pos, sizeof(header));
		pos += sizeof(header);

		if (header.magic != IMAGE_MAGIC) {
			break;
		}
		if (header.size > (size - pos)) {
			return -EINVAL;
		}

		header.name[sizeof(header.name) - 1U] = '\0';
		if (strcmp(header.name, name) == 0) {
			*image = pos;
			*image_size = header.size;
			return 0;
		}

		pos += header.size;
	}

	return -ENOENT;
}

/*
 * Copy an image's code to SPM_FW_BASE and describe it in "fw". The normal
 * world may change the image meanwhile: each part is read once, then checked.
 */
static int copy_image(const uint8_t *image, size_t size, struct spm_fw *fw)
{
	struct image_trailer trailer;
	uint16_t words;
	size_t code_size;

	if (size < (sizeof(words) + sizeof(trailer))) {
		return -EINVAL;
	}

	(void)memcpy(&words, image, sizeof(words));
	image += sizeof(words);
	size -= sizeof(words);

	code_size = (size_t)words * sizeof(uint32_t);
	if ((code_size > SPM_FW_SIZE) ||
	    (code_size > (size - sizeof(trailer)))) {
		return -EINVAL;
	}

	(void)memcpy(&trailer, image + code_size, sizeof(trailer));
	if ((trailer.fetch_words == 0U) || (trailer.fetch_words > words)) {
		return -EINVAL;
	}

	(void)memcpy((void *)SPM_FW_BASE, image, code_size);
	/* The PCM fetches the code from DRAM */
	dsbsy();

	fw->words = trailer.fetch_words;
	fw->replaces_itself = trailer.replace != 0U;
	(void)memcpy(fw->vectors, trailer.vectors, sizeof(fw->vectors));

	return 0;
}

/* A buffer in the normal world's DRAM, below 4 GiB like the SPM's view */
static bool payload_valid(uintptr_t addr, size_t size)
{
	if ((size == 0U) || (size > PAYLOAD_MAX_SIZE) || (addr < DRAM_BASE) ||
	    (addr > ((ULL(1) << 32) - size))) {
		return false;
	}

	return ((addr + size) <= TZRAM_BASE) ||
	       (addr >= (TZRAM_BASE + TZRAM_SIZE));
}

static int load_payload(uintptr_t addr, size_t size)
{
	const uintptr_t base = round_down(addr, PAGE_SIZE);
	const size_t map_size = round_up(addr + size, PAGE_SIZE) - base;
	const uint8_t *payload = (const uint8_t *)addr;
	struct spm_fw fw;
	size_t image = 0U;
	size_t image_size = 0U;
	int ret;

	if (mmap_add_dynamic_region(base, base, map_size,
				    MT_MEMORY | MT_RO | MT_NS) != 0) {
		return -ENOMEM;
	}

	ret = find_image(payload, size, programs[program].name, &image,
			 &image_size);
	if (ret == 0) {
		ret = copy_image(payload + image, image_size, &fw);
	}

	(void)mmap_remove_dynamic_region(base, map_size);

	return (ret == 0) ? spm_start(&fw) : ret;
}

/*
 * Take the firmware from BL33. This works once, and not at all once the OS
 * may be running: an address and size of 0 say that there is none.
 */
int spm_fw_load(uintptr_t addr, size_t size)
{
	int ret;

	spin_lock(&window_lock);

	if (window_closed) {
		ret = -EPERM;
	} else if ((addr == 0U) && (size == 0U)) {
		NOTICE("SPM: BL33 has no firmware, no system suspend\n");
		ret = 0;
	} else if (!payload_valid(addr, size)) {
		ret = -EINVAL;
	} else if (program < 0) {
		ret = -ENOENT;
	} else {
		ret = load_payload(addr, size);
		if (ret == 0) {
			NOTICE("SPM: running %s\n", programs[program].name);
		} else {
			ERROR("SPM: cannot run %s (%d)\n",
			      programs[program].name, ret);
		}
	}

	window_closed = true;

	spin_unlock(&window_lock);

	return ret;
}

void spm_fw_close_window(void)
{
	spin_lock(&window_lock);
	window_closed = true;
	spin_unlock(&window_lock);
}
