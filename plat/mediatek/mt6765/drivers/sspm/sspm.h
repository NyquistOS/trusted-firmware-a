/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef SSPM_H
#define SSPM_H

#include <stdint.h>

#include <lib/utils_def.h>
#include <platform_def.h>

/*
 * SSPM mailboxes: 32 slots of 4 bytes each, and a control block with an
 * IN_IRQ register, whose bits the AP sets to signal the SSPM, and an OUT_IRQ
 * register, whose bits the SSPM sets to answer and the AP clears.
 */
#define SSPM_MBOX_BASE(n)		(SSPM_MBOX0_BASE + ((n) * U(0x10000)))
#define SSPM_MBOX_SLOT(n, s)		(SSPM_MBOX_BASE(n) + ((s) * U(4)))
#define SSPM_MBOX_IN_IRQ(n)		(SSPM_MBOX_BASE(n) + U(0x1000))
#define SSPM_MBOX_OUT_IRQ(n)		(SSPM_MBOX_BASE(n) + U(0x1004))
#define SSPM_MBOX_SLOTS			U(32)

/* SPM commands of the SSPM firmware, around a system suspend */
#define SSPM_SPM_SUSPEND		U(0)
#define SSPM_SPM_RESUME			U(1)

int sspm_spm_command(uint32_t cmd);

#endif /* SSPM_H */
