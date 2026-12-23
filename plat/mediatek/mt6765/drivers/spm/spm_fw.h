/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef SPM_FW_H
#define SPM_FW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <lib/utils_def.h>

/* DRAM types of the preloader's EMI_INFO boot tag */
#define SPM_DRAM_TYPE_LPDDR3		U(3)
#define SPM_DRAM_TYPE_LPDDR4		U(5)
#define SPM_DRAM_TYPE_LPDDR4X		U(6)

#define SPM_FW_VECTORS			U(16)

/* A PCM program, copied to SPM_FW_BASE */
struct spm_fw {
	uint32_t words;			/* length, in 32-bit words */
	bool replaces_itself;		/* the PCM may fetch other code later */
	uint32_t vectors[SPM_FW_VECTORS];
};

void spm_fw_select(uint32_t dram_type, uint32_t data_rate);
int spm_fw_index(void);
uint32_t spm_fw_dram_type(void);

int spm_fw_load(uintptr_t addr, size_t size);
void spm_fw_close_window(void);

#endif /* SPM_FW_H */
