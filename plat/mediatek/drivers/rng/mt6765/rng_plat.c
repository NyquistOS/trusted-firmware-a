/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <drivers/delay_timer.h>
#include <lib/mmio.h>
#include <lib/spinlock.h>
#include <plat/common/plat_trng.h>

#include "rng_plat.h"

static spinlock_t trng_lock;

static int trng_wait(uintptr_t reg, uint32_t mask, uint32_t val,
		     uint32_t timeout_us)
{
	uint64_t timeout = timeout_init_us(timeout_us);

	while ((mmio_read_32(reg) & mask) != val) {
		if (timeout_elapsed(timeout)) {
			return -ETIMEDOUT;
		}
	}

	return 0;
}

/* One sampling run per word, as MediaTek's own driver for this SoC does */
static int trng_read_word(uint32_t *val)
{
	int ret;

	/* The data register may predate this run: drop it */
	(void)mmio_read_32(TRNG_DATA);

	mmio_setbits_32(TRNG_CTRL, TRNG_CTRL_START);
	ret = trng_wait(TRNG_CTRL, TRNG_CTRL_RDY, TRNG_CTRL_RDY,
			TRNG_TIMEOUT_US);
	if (ret == 0) {
		*val = mmio_read_32(TRNG_DATA);
	}
	mmio_clrbits_32(TRNG_CTRL, TRNG_CTRL_START);

	return ret;
}

static int trng_read_locked(uint32_t *val, unsigned int num)
{
	unsigned int i;
	int ret;

	/* Ungate the TRNG clock */
	mmio_write_32(TRNG_PDN_CLR, TRNG_PDN_VALUE);
	ret = trng_wait(TRNG_PDN_STATUS, TRNG_PDN_VALUE, 0U,
			TRNG_PDN_TIMEOUT_US);

	for (i = 0U; (ret == 0) && (i < num); i++) {
		ret = trng_read_word(&val[i]);
	}

	mmio_write_32(TRNG_PDN_SET, TRNG_PDN_VALUE);

	return ret;
}

int mtk_trng_read(uint32_t *val, unsigned int num)
{
	int ret;

	assert(val != NULL);

	spin_lock(&trng_lock);
	ret = trng_read_locked(val, num);
	spin_unlock(&trng_lock);

	return ret;
}

bool plat_get_entropy(uint64_t *out)
{
	uint32_t val[2];

	assert(out != NULL);

	if (mtk_trng_read(val, 2U) != 0) {
		return false;
	}

	*out = ((uint64_t)val[0] << 32) | val[1];

	return true;
}
