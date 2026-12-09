/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <arch.h>
#include <asm_macros.S>
#include <platform_def.h>

	.globl	plat_is_my_cpu_primary
	.globl	plat_my_core_pos
	.globl	plat_arm_calc_core_pos
	.globl	plat_reset_handler
	.globl	platform_mem_init

func plat_is_my_cpu_primary
	mrs	x0, mpidr_el1
	and	x0, x0, #(MPIDR_CLUSTER_MASK | MPIDR_CPU_MASK)
	cmp	x0, #PLAT_PRIMARY_CPU
	cset	x0, eq
	ret
endfunc plat_is_my_cpu_primary

	/* -----------------------------------------------------
	 * unsigned int plat_my_core_pos(void);
	 * unsigned int plat_arm_calc_core_pos(u_register_t mpidr);
	 *
	 * CorePos = CoreId + (ClusterId << 2)
	 * -----------------------------------------------------
	 */
func plat_my_core_pos
	mrs	x0, mpidr_el1
	b	plat_arm_calc_core_pos
endfunc plat_my_core_pos

func plat_arm_calc_core_pos
	and	x1, x0, #MPIDR_CPU_MASK
	and	x0, x0, #MPIDR_CLUSTER_MASK
	add	x0, x1, x0, lsr #6
	ret
endfunc plat_arm_calc_core_pos

	/* -----------------------------------------------------
	 * void plat_reset_handler(void);
	 *
	 * CNTFRQ_EL0 is UNKNOWN out of reset and can only be
	 * written from EL3, so program it on every CPU.
	 * Clobbers: x0
	 * -----------------------------------------------------
	 */
func plat_reset_handler
	mov_imm	x0, SYS_COUNTER_FREQ_IN_TICKS
	msr	cntfrq_el0, x0
	ret
endfunc plat_reset_handler

	/* DRAM is set up by the preloader */
func platform_mem_init
	ret
endfunc platform_mem_init
