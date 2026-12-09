/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef PLAT_SIP_CALLS_H
#define PLAT_SIP_CALLS_H

#include <lib/utils_def.h>

#define MTK_PLAT_SIP_NUM_CALLS		U(2)

/*
 * Four 32-bit words from the TRNG, in x0 - x3, if x1 holds
 * MTK_SIP_GET_RND_MAGIC. All four are 0 on failure. Used by the Linux
 * "arm,sec-rng" driver.
 */
#define MTK_SIP_KERNEL_GET_RND_AARCH32	U(0x8200026a)
#define MTK_SIP_KERNEL_GET_RND_AARCH64	U(0xc200026a)
#define MTK_SIP_GET_RND_MAGIC		U(0x74726e67)	/* "trng" */

#endif /* PLAT_SIP_CALLS_H */
