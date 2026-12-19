/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef MTSPMC_PRIVATE_H
#define MTSPMC_PRIVATE_H

#include <lib/utils_def.h>
#include <platform_def.h>

#define SPM_POWERON_CONFIG_EN		(SPM_BASE + U(0x000))
#define SPM_PROJECT_CODE		(U(0xb16) << 16)
#define SPM_BCLK_CG_EN			BIT_32(0)
#define SPM_MD_BCLK_CG_EN		BIT_32(1)

/* STANDBYWFI of each CPU, from MP0 CPU0 up */
#define SPM_CPU_IDLE_STA		(SPM_BASE + U(0x174))
#define CPU_IDLE_STA_STANDBYWFI_SHIFT	U(10)

#define SPM_PWR_STATUS			(SPM_BASE + U(0x180))
#define PWR_STATUS_MP0_CPUTOP		BIT_32(8)
#define PWR_STATUS_MP0_CPU0_SHIFT	U(9)
#define PWR_STATUS_MP1_CPUTOP		BIT_32(15)
#define PWR_STATUS_MP1_CPU0_SHIFT	U(16)

#define SPM_MP0_CPUTOP_PWR_CON		(SPM_BASE + U(0x204))
#define SPM_MP0_CPU0_PWR_CON		(SPM_BASE + U(0x208))
#define SPM_MP1_CPUTOP_PWR_CON		(SPM_BASE + U(0x218))
#define SPM_MP1_CPU0_PWR_CON		(SPM_BASE + U(0x21c))
#define SPM_BYPASS_SPMC			(SPM_BASE + U(0x2b4))

#define PWRCTRL_PWR_RST_B		BIT_32(0)
#define PWRCTRL_PWR_ON			BIT_32(2)
#define PWRCTRL_PWR_ON_2ND		BIT_32(3)
#define PWRCTRL_PWR_CLK_DIS		BIT_32(4)

/* Bus protection between the CPU clusters and the infra */
#define INFRA_TOPAXI_PROTECTEN_STA1_1	(INFRACFG_AO_BASE + U(0x258))
#define INFRA_TOPAXI_PROTECTEN_1_SET	(INFRACFG_AO_BASE + U(0x2a8))
#define INFRA_TOPAXI_PROTECTEN_1_CLR	(INFRACFG_AO_BASE + U(0x2ac))
#define MP0_CPUTOP_PROT_MASK		(BIT_32(10) | BIT_32(12) | \
					 BIT_32(13) | BIT_32(26))
#define MP1_CPUTOP_PROT_MASK		(BIT_32(11) | BIT_32(14) | \
					 BIT_32(15) | BIT_32(27))

#endif /* MTSPMC_PRIVATE_H */
