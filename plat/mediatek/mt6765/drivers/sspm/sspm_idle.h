/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef SSPM_IDLE_H
#define SSPM_IDLE_H

#include <stdbool.h>
#include <stdint.h>

bool sspm_idle_ready(void);
void sspm_idle_set_online(uint32_t cpus);
int sspm_idle_pause(void);
void sspm_idle_resume(void);
void sspm_idle_allow_cluster_off(unsigned int cluster, bool allow);
void sspm_idle_arm_cpu_off(unsigned int core_pos);

#endif /* SSPM_IDLE_H */
