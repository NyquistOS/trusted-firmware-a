/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef SPM_VCOREFS_H
#define SPM_VCOREFS_H

#include <stdint.h>

#include <lib/utils_def.h>

/* INIT flags: keep Vcore (DVS) or DRAM (DFS) scaling disabled */
#define VCOREFS_FLAG_DIS_DVS		BIT_32(0)
#define VCOREFS_FLAG_DIS_DFS		BIT_32(1)

/* INIT Vcore modes: nominal, high, low, aging margin */
#define VCOREFS_VMODE_NORMAL		U(0)
#define VCOREFS_VMODE_HV		U(1)
#define VCOREFS_VMODE_LV		U(2)
#define VCOREFS_VMODE_AGING		U(3)

int spm_vcorefs_init(uint32_t flags, uint32_t vmode, uint32_t *fw_idx);
int spm_vcorefs_start(void);

#endif /* SPM_VCOREFS_H */
