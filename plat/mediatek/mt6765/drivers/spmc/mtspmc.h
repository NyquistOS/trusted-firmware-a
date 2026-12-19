/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef MTSPMC_H
#define MTSPMC_H

#include <stdbool.h>
#include <stdint.h>

void spmc_init(void);

void spm_poweron_cpu(unsigned int cluster, unsigned int cpu);
bool spm_poweroff_cpu(unsigned int cluster, unsigned int cpu,
		      unsigned int timeout_us);
void spm_poweron_cluster(unsigned int cluster);
bool spm_poweroff_cluster(unsigned int cluster, unsigned int timeout_us);

bool spm_get_cpu_powerstate(unsigned int cluster, unsigned int cpu);
bool spm_get_cluster_powerstate(unsigned int cluster);
bool spm_get_cpu_standbywfi(unsigned int cluster, unsigned int cpu);

void mcucfg_init_archstate(unsigned int cluster, unsigned int cpu, bool arm64);
void mcucfg_set_bootaddr(unsigned int cluster, unsigned int cpu,
			 uintptr_t bootaddr);

#endif /* MTSPMC_H */
