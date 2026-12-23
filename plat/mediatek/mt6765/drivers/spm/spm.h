/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef SPM_H
#define SPM_H

#include <stdbool.h>
#include <stdint.h>

#include <spm_fw.h>

/* What the firmware is asked to do, and what may stop it or wake it up */
struct spm_scenario {
	uint32_t flags;
	uint32_t flags1;
	uint32_t standby;		/* SPM_AP_STANDBY_CON */
	uint32_t src_mask;
	uint32_t src2_mask;
	uint32_t src3_mask;
	uint32_t wake_sources;
	uint32_t wake_ext_sources;
	bool all_cpus_in_wfi;
};

void spm_init(void);
int spm_start(const struct spm_fw *new_fw);
bool spm_running(void);

void spm_lock_get(void);
void spm_lock_release(void);

int spm_set_vcore_dvfs(bool scale_vcore, bool scale_dram);
void spm_set_vcore_cmd(unsigned int cmd, uint32_t uv);

void spm_enter_scenario(const struct spm_scenario *scenario,
			uint32_t extra_flags);
uint32_t spm_vcore_dvfs_flags(void);

#endif /* SPM_H */
