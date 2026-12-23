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
void spmc_resume(void);
void spmc_set_resume_cpu(unsigned int core_pos);

bool spmc_cluster_powered(unsigned int cluster);
bool spmc_cluster_on(unsigned int cluster);
bool spmc_cluster_off(unsigned int cluster);

bool spmc_cpu_powered(unsigned int cluster, unsigned int cpu);
bool spmc_cpu_on(unsigned int cluster, unsigned int cpu, uintptr_t entry);
bool spmc_cpu_off(unsigned int cluster, unsigned int cpu);
void spmc_cpu_set_entry(unsigned int cluster, unsigned int cpu,
			uintptr_t entry);

#endif /* MTSPMC_H */
