/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef MCUCFG_H
#define MCUCFG_H

#include <lib/utils_def.h>
#include <platform_def.h>

/* Per-cluster AXI configuration */
#define MCUCFG_MP0_AXI_CONFIG		(MCUCFG_BASE + U(0x002c))
#define MCUCFG_MP1_AXI_CONFIG		(MCUCFG_BASE + U(0x022c))
#define MCUCFG_AXI_ACINACTM		BIT_32(4)

/* Reset vector (one 64-bit slot per CPU) and AArch64 reset state */
#define MCUCFG_MP0_MISC_CONFIG2		(MCUCFG_BASE + U(0x0038))
#define MCUCFG_MP0_MISC_CONFIG3		(MCUCFG_BASE + U(0x003c))
#define MCUCFG_MP1_MISC_CONFIG2		(MCUCFG_BASE + U(0x0238))
#define MCUCFG_MP1_MISC_CONFIG3		(MCUCFG_BASE + U(0x023c))
#define MCUCFG_BOOTADDR_STRIDE_SHIFT	U(3)
#define MCUCFG_AA64NAA32_SHIFT		U(12)

#define MCUCFG_MP0_RW_RSVD0		(MCUCFG_BASE + U(0x006c))

/*
 * Interrupt polarity inverters in front of the GIC SPIs (INT_POL_CTLn, one bit
 * per SPI) and their secure access enables (SEC_POL_CTL_ENn, same layout).
 * While a SEC_POL_CTL_EN bit is set, only secure writes may change the
 * matching inverter bit.
 */
#define MCUCFG_SEC_POL_CTL_EN0		(MCUCFG_BASE + U(0x0a00))
#define MCUCFG_INT_POL_CTL0		(MCUCFG_BASE + U(0x0a80))
#define MCUCFG_NR_INT_POL_CTL		U(20)

/*
 * Participation of the CPUs in the GIC-500 1-of-N SPI distribution (SPIs
 * routed with GICD_IROUTER.IRM == 1). ACTIVE_SEL selects whether the set of
 * participating CPUs is tracked by hardware (1) or taken from the ACTIVE_CPU
 * mask (0, software mode).
 */
#define MCUCFG_GIC_INT_MASK		(MCUCFG_BASE + U(0x05e8))
#define GIC500_ACTIVE_SEL_SHIFT		U(3)
#define GIC500_ACTIVE_SEL_MASK		(U(0x7) << GIC500_ACTIVE_SEL_SHIFT)
#define GIC500_ACTIVE_SEL_SW		(U(0x0) << GIC500_ACTIVE_SEL_SHIFT)
#define GIC500_ACTIVE_CPU_SHIFT		U(16)
#define GIC500_ACTIVE_CPU_MASK		(U(0xff) << GIC500_ACTIVE_CPU_SHIFT)

/* CPUXGPT: the system counter feeding the generic timers */
#define MCUCFG_CPUXGPT_CTL		(MCUCFG_BASE + U(0x0670))
#define MCUCFG_CPUXGPT_INDEX		(MCUCFG_BASE + U(0x0674))
#define CPUXGPT_IDX_CTL			U(0x0)
#define CPUXGPT_CTL_EN			BIT_32(0)
#define CPUXGPT_CTL_CLK_DIV_MASK	(U(0x7) << 8)
#define CPUXGPT_CTL_CLK_DIV2		(U(0x2) << 8)

/*
 * Write FIFO on the MCUSYS path to the EMI (DRAM controller). MediaTek
 * documents the register only as a whole: all four enable bits are set.
 */
#define MCUCFG_EMI_WFIFO		(MCUCFG_BASE + U(0x0b5c))
#define MCUCFG_EMI_WFIFO_EN		U(0xf)

#define MCUCFG_MCU_ALL_PWR_ON_CTRL	(MCUCFG_BASE + U(0x0b58))

/* Per-cluster and per-CPU SPMC control */
#define MCUCFG_MP0_SPMC			(MCUCFG_BASE + U(0x0788))
#define MCUCFG_MP1_SPMC			(MCUCFG_BASE + U(0x078c))
#define MCUCFG_MP0_CPU0_SPMC_CTL	(MCUCFG_BASE + U(0x1c30))
#define MCUCFG_MP1_CPU0_SPMC_CTL	(MCUCFG_BASE + U(0x3c30))
#define SPMC_SW_NO_WAIT_Q		BIT_32(1)
#define SPMC_SW_COQ_DIS			BIT_32(25)

#endif /* MCUCFG_H */
