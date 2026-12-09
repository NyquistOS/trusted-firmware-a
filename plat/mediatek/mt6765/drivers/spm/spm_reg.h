/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef SPM_REG_H
#define SPM_REG_H

#include <lib/utils_def.h>

#include <platform_def.h>

/* SPM registers used by BL31 (MediaTek's mt_spm_reg.h for MT6765) */
#define POWERON_CONFIG_EN		(SPM_BASE + U(0x000))
#define SPM_POWER_ON_VAL0		(SPM_BASE + U(0x004))
#define SPM_POWER_ON_VAL1		(SPM_BASE + U(0x008))
#define SPM_CLK_CON			(SPM_BASE + U(0x00c))
#define SPM_CLK_SETTLE			(SPM_BASE + U(0x010))
#define SPM_AP_STANDBY_CON		(SPM_BASE + U(0x014))
#define PCM_CON0			(SPM_BASE + U(0x018))
#define PCM_CON1			(SPM_BASE + U(0x01c))
#define PCM_IM_PTR			(SPM_BASE + U(0x020))
#define PCM_IM_LEN			(SPM_BASE + U(0x024))
#define PCM_REG_DATA_INI		(SPM_BASE + U(0x028))
#define PCM_PWR_IO_EN			(SPM_BASE + U(0x02c))
#define PCM_TIMER_VAL			(SPM_BASE + U(0x030))
#define PCM_WDT_VAL			(SPM_BASE + U(0x034))
#define PCM_EVENT_VECTOR(n)		(SPM_BASE + U(0x040) + ((n) * 4U))
#define SPM_SWINT_CLR			(SPM_BASE + U(0x094))
#define SPM_CPU_WAKEUP_EVENT		(SPM_BASE + U(0x0b0))
#define SPM_IRQ_MASK			(SPM_BASE + U(0x0b4))
#define SPM_SRC_REQ			(SPM_BASE + U(0x0b8))
#define SPM_SRC_MASK			(SPM_BASE + U(0x0bc))
#define SPM_SRC2_MASK			(SPM_BASE + U(0x0c0))
#define SPM_WAKEUP_EVENT_MASK		(SPM_BASE + U(0x0c4))
#define SPM_WAKEUP_EVENT_EXT_MASK	(SPM_BASE + U(0x0c8))
#define DDR_EN_DBC_LEN			(SPM_BASE + U(0x0d8))
#define SPM_SRC3_MASK			(SPM_BASE + U(0x0e0))
#define PCM_REG0_DATA			(SPM_BASE + U(0x100))
#define PCM_REG1_DATA			(SPM_BASE + U(0x104))
#define PCM_REG13_DATA			(SPM_BASE + U(0x134))
#define PCM_REG15_DATA			(SPM_BASE + U(0x13c))
#define PCM_REG12_EXT_DATA		(SPM_BASE + U(0x144))
#define SPM_IRQ_STA			(SPM_BASE + U(0x158))
#define SPM_WAKEUP_STA			(SPM_BASE + U(0x15c))
#define SPM_WAKEUP_EXT_STA		(SPM_BASE + U(0x160))
#define SUBSYS_IDLE_STA			(SPM_BASE + U(0x170))
#define PCM_FSM_STA			(SPM_BASE + U(0x178))
#define SRC_REQ_STA			(SPM_BASE + U(0x17c))
#define MP0_CPUTOP_PWR_CON		(SPM_BASE + U(0x204))
#define MP0_CPU0_PWR_CON		(SPM_BASE + U(0x208))
#define MP1_CPUTOP_PWR_CON		(SPM_BASE + U(0x218))
#define MP1_CPU0_PWR_CON		(SPM_BASE + U(0x21c))
#define SPM_MAS_PAUSE_MASK_B		(SPM_BASE + U(0x408))
#define SPM_MAS_PAUSE2_MASK_B		(SPM_BASE + U(0x40c))
#define SPM_BSI_D0_SR			(SPM_BASE + U(0x41c))
#define SPM_BSI_D1_SR			(SPM_BASE + U(0x420))
#define SPM_BSI_D2_SR			(SPM_BASE + U(0x424))
#define AP_MDSRC_REQ			(SPM_BASE + U(0x430))
#define MP0_CPU0_WFI_EN			(SPM_BASE + U(0x530))
#define ROOT_CPUTOP_ADDR		(SPM_BASE + U(0x570))
#define ROOT_CORE_ADDR			(SPM_BASE + U(0x574))
#define SW2SPM_MAILBOX_1		(SPM_BASE + U(0x5f0))
#define SPM_SW_FLAG			(SPM_BASE + U(0x600))
#define SPM_SW_DEBUG			(SPM_BASE + U(0x604))
#define SPM_SW_RSV_0			(SPM_BASE + U(0x608))
#define SPM_SW_RSV_2			(SPM_BASE + U(0x610))
#define SPM_PASR_DPD_0			(SPM_BASE + U(0x630))
#define SPM_PASR_DPD_1			(SPM_BASE + U(0x634))
#define SPM_SW_RSV_9			(SPM_BASE + U(0x658))
#define DVFSRC_EVENT_MASK_CON		(SPM_BASE + U(0x690))
#define DVFSRC_EVENT_SEL		(SPM_BASE + U(0x698))
#define SPM_DFS_LEVEL			(SPM_BASE + U(0x6b0))
#define SPM_DVS_LEVEL			(SPM_BASE + U(0x6b4))
#define SPARE_ACK_MASK			(SPM_BASE + U(0x6f4))
#define SPM2CONN_ACK_WAIT_CYCLE		(SPM_BASE + U(0x6fc))
#define SPM_DVFS_CMD(n)			(SPM_BASE + U(0x710) + ((n) * 4U))
#define WDT_LATCH_SPARE0_FIX		(SPM_BASE + U(0x780))
#define SPM_PC_TRACE_CON		(SPM_BASE + U(0x8c0))

/* Wake-up CPU (MPx_CPUn_WFI_EN) */
#define SPM_CPU_WFI_EN(cpu)		(MP0_CPU0_WFI_EN + ((cpu) * 4U))

/* Writes to most SPM registers need the project code in the upper half */
#define SPM_REGWR_CFG_KEY		(U(0xb16) << 16)

/* POWERON_CONFIG_EN */
#define BCLK_CG_EN			BIT_32(0)
#define MD_BCLK_CG_EN			BIT_32(1)

/* SPM_POWER_ON_VAL1 */
#define POWER_ON_VAL1_DEF		U(0x00815838)

/* SPM_CLK_CON */
#define SPM_CLK_CON_INIT		((U(0x3) << 2) | BIT_32(5) | BIT_32(6) | \
					 BIT_32(12) | BIT_32(13) |		\
					 (U(0x10) << 23) | BIT_32(30))

/* PCM_CON0 */
#define PCM_KICK_L			BIT_32(0)
#define IM_KICK_L			BIT_32(1)
#define PCM_CK_EN			BIT_32(2)
#define EN_IM_SLEEP_DVS			BIT_32(3)
#define PCM_SW_RESET			BIT_32(15)

/* PCM_CON1 */
#define IM_SLAVE			BIT_32(0)
#define MIF_APBEN			BIT_32(3)
#define PCM_TIMER_EN			BIT_32(5)
#define IM_NONRP_EN			BIT_32(6)
#define PCM_WDT_EN			BIT_32(8)
#define PCM_WDT_WAKE_MODE		BIT_32(9)
#define SPM_SRAM_ISOINT_B		BIT_32(11)
#define EVENT_LOCK_EN			BIT_32(12)
#define SCP_APB_INTERNAL_EN		BIT_32(14)

/* PCM_PWR_IO_EN */
#define PCM_PWRIO_EN_R0			BIT_32(0)
#define PCM_PWRIO_EN_R7			BIT_32(7)
#define PCM_RF_SYNC_R0			BIT_32(16)
#define PCM_RF_SYNC_R7			BIT_32(23)

/* PCM_FSM_STA */
#define PCM_FSM_STA_MASK		U(0x7fffff)
#define PCM_FSM_STA_DEF			U(0x00048490)
#define PCM_FSM_IM_STATE_MASK		(U(0x7) << 7)
#define PCM_FSM_IM_STATE_READY		(U(0x4) << 7)

/* SPM_IRQ_MASK */
#define ISRM_TWAM			BIT_32(2)
#define ISRM_RET_IRQ_AUX		(U(0x1ff) << 9)
#define ISRM_ALL_EXC_TWAM		ISRM_RET_IRQ_AUX
#define ISRM_ALL			(ISRM_ALL_EXC_TWAM | ISRM_TWAM)

/* SPM_IRQ_STA */
#define ISRS_TWAM			BIT_32(2)
#define ISRS_PCM_RETURN			BIT_32(3)
#define ISRC_ALL_EXC_TWAM		ISRS_PCM_RETURN
#define ISRC_ALL			(ISRC_ALL_EXC_TWAM | ISRS_TWAM)

/* SPM_SWINT_CLR */
#define PCM_SW_INT0			BIT_32(0)
#define PCM_SW_INT_ALL			U(0x3ff)

/* SPM_WAKEUP_EVENT_MASK */
#define SPM_WAKEUP_EVENT_MASK_DEF	U(0xf0f92218)

/* SPM_SRC_REQ */
#define SPM_APSRC_REQ			BIT_32(0)
#define SPM_F26M_REQ			BIT_32(1)
#define SPM_INFRA_REQ			BIT_32(3)
#define SPM_VRF18_REQ			BIT_32(4)
#define SPM_DDREN_REQ			BIT_32(7)

/* SPM_SRC_MASK */
#define CSYSPWREQ_MASK			BIT_32(0)

/* SPM2CONN_ACK_WAIT_CYCLE: 30 cycles for APSRC, DDREN and DDREN2 */
#define SPM2CONN_ACK_WAIT_CYCLE_VALUE	((U(30) << 0) | (U(30) << 8) | \
					 (U(30) << 16))
#define SPM2CONN_ACK_WAIT_MASK_VALUE	(BIT_32(24) | BIT_32(25) | BIT_32(26))

/* SPARE_ACK_MASK */
#define SPARE_ACK_MASK_B_BIT0		BIT_32(0)
#define SPARE_ACK_MASK_B_BIT1		BIT_32(1)

/* SPM_PC_TRACE_CON */
#define SPM_PC_TRACE_OFFSET		U(0x8)
#define SPM_PC_TRACE_HW_EN		BIT_32(16)

/* AP_MDSRC_REQ */
#define AP_MDSMSRC_REQ			BIT_32(0)

/* PCM timer and watchdog, in 32 kHz ticks */
#define PCM_WDT_TIMEOUT			(U(30) * U(32768))
#define PCM_TIMER_MAX			(U(0xffffffff) - PCM_WDT_TIMEOUT)

/* Wake-up sources (SPM_WAKEUP_EVENT_MASK, PCM r12) */
#define WAKE_SRC_R12_PCM_TIMER			BIT_32(0)
#define WAKE_SRC_R12_SSPM_WDT_EVENT_B		BIT_32(1)
#define WAKE_SRC_R12_KP_IRQ_B			BIT_32(2)
#define WAKE_SRC_R12_APWDT_EVENT_B		BIT_32(3)
#define WAKE_SRC_R12_CONN2AP_SPM_WAKEUP_B	BIT_32(5)
#define WAKE_SRC_R12_EINT_EVENT_B		BIT_32(6)
#define WAKE_SRC_R12_CONN_WDT_IRQ_B		BIT_32(7)
#define WAKE_SRC_R12_CCIF0_EVENT_B		BIT_32(8)
#define WAKE_SRC_R12_SSPM_SPM_IRQ_B		BIT_32(10)
#define WAKE_SRC_R12_SCP_SPM_IRQ_B		BIT_32(11)
#define WAKE_SRC_R12_SCP_WDT_EVENT_B		BIT_32(12)
#define WAKE_SRC_R12_USB_CDSC_B			BIT_32(14)
#define WAKE_SRC_R12_USB_POWERDWN_B		BIT_32(15)
#define WAKE_SRC_R12_SYS_TIMER_EVENT_B		BIT_32(16)
#define WAKE_SRC_R12_EINT_EVENT_SECURE_B	BIT_32(17)
#define WAKE_SRC_R12_CCIF1_EVENT_B		BIT_32(18)
#define WAKE_SRC_R12_SYS_CIRQ_IRQ_B		BIT_32(22)
#define WAKE_SRC_R12_MD2AP_PEER_EVENT_B		BIT_32(23)
#define WAKE_SRC_R12_CSYSPWREQ_B		BIT_32(24)
#define WAKE_SRC_R12_MD1_WDT_B			BIT_32(25)
#define WAKE_SRC_R12_CLDMA_EVENT_B		BIT_32(26)
#define WAKE_SRC_R12_SEJ_WDT_GPT_B		BIT_32(27)

/* SPM_BSI_D0_SR (backup of SPM_WAKEUP_MISC) */
#define WAKE_MISC_TWAM			BIT_32(18)
#define WAKE_MISC_PCM_TIMER		BIT_32(19)
#define WAKE_MISC_CPU_WAKE		BIT_32(20)

/* PCM firmware flags (SPM_SW_FLAG) */
#define SPM_FLAG_DIS_CPU_PDN		BIT_32(0)
#define SPM_FLAG_DIS_INFRA_PDN		BIT_32(1)
#define SPM_FLAG_DIS_VCORE_DVS		BIT_32(3)
#define SPM_FLAG_DIS_VCORE_DFS		BIT_32(4)
#define SPM_FLAG_DIS_ATF_ABORT		BIT_32(7)
#define SPM_FLAG_RUN_COMMON_SCENARIO	BIT_32(10)
#define SPM_FLAG_DISABLE_MMSYS_DVFS	BIT_32(15)
#define SPM_FLAG_SUSPEND_OPTION		BIT_32(19)

/* PCM firmware flags 1 (SPM_SW_RSV_2) */
#define SPM_FLAG1_DISABLE_MCDSR		BIT_32(6)

#endif /* SPM_REG_H */
