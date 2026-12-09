/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef RNG_PLAT_H
#define RNG_PLAT_H

#include <stdint.h>

#include <lib/utils_def.h>
#include <platform_def.h>

#define TRNG_TIMEOUT_US		U(10000)
#define TRNG_PDN_TIMEOUT_US	U(100)

#define TRNG_CTRL		(TRNG_BASE + U(0x0000))
#define TRNG_DATA		(TRNG_BASE + U(0x0008))
#define TRNG_CTRL_RDY		BIT_32(31)
#define TRNG_CTRL_START		BIT_32(0)

/* TRNG clock gate in INFRACFG_AO */
#define TRNG_PDN_SET		(INFRACFG_AO_BASE + U(0x0088))
#define TRNG_PDN_CLR		(INFRACFG_AO_BASE + U(0x008c))
#define TRNG_PDN_STATUS		(INFRACFG_AO_BASE + U(0x0094))
#define TRNG_PDN_VALUE		BIT_32(9)

/* Read num 32-bit words from the TRNG. Returns 0 on success. */
int mtk_trng_read(uint32_t *val, unsigned int num);

#endif /* RNG_PLAT_H */
