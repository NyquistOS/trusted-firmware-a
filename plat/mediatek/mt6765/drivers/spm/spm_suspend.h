/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef SPM_SUSPEND_H
#define SPM_SUSPEND_H

#include <stdbool.h>
#include <stdint.h>

void spm_suspend_args(uint32_t pcm_flags, uint32_t pcm_flags1,
		      uint32_t timer_val, uint32_t resource_usage);
int spm_pwr_ctrl_set(unsigned int id, unsigned int index, uint32_t val);
uint32_t spm_pwr_ctrl_get(unsigned int id, unsigned int index);
void spm_suspend_pcm_wdt(bool enable, uint32_t time);
int spm_suspend_reg_irq(uint32_t irq, uint32_t index);
void spm_suspend_set_pending_irqs(void);

void spm_suspend(void);
void spm_suspend_finish(void);

#endif /* SPM_SUSPEND_H */
