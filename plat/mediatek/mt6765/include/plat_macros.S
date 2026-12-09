/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef PLAT_MACROS_S
#define PLAT_MACROS_S

	/* ---------------------------------------------------------------
	 * The platform has no console by default, so there is nothing
	 * useful to add to the crash report.
	 * Clobbers: x0 - x10, x16, x17, sp
	 * ---------------------------------------------------------------
	 */
	.macro plat_crash_print_regs
	.endm

#endif /* PLAT_MACROS_S */
