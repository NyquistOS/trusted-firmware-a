/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef SPM_REG_H
#define SPM_REG_H

#include <lib/utils_def.h>

#include <platform_def.h>

/* Most registers only take a write with this key in the upper half */
#define SPM_KEY				(U(0xb16) << 16)

#define SPM_POWERON_CONFIG_EN		(SPM_BASE + U(0x000))
#define BCLK_CG_EN			BIT_32(0)
#define MD_BCLK_CG_EN			BIT_32(1)

/* Values that the PCM registers r0 and r7 start from */
#define SPM_POWER_ON_VAL0		(SPM_BASE + U(0x004))
#define SPM_POWER_ON_VAL1		(SPM_BASE + U(0x008))
#define POWER_ON_VAL1_RESET		U(0x00815838)

#define SPM_CLK_CON			(SPM_BASE + U(0x00c))
#define SYSCLK1_EN_CTRL(x)		((x) << 2)
#define SPM_LOCK_INFRA_DCM		BIT_32(5)
#define EXT_SRCCLKEN_MASK(x)		((x) << 6)
#define CLKSQ1_SEL_CTRL			BIT_32(12)
#define SRCLKEN0_EN			BIT_32(13)
#define SYSCLK1_SRC_MASK_B(x)		((x) << 23)
#define SCP_SRCLKEN_MASK_B		BIT_32(30)

/* Settle time of the 26 MHz clock, in 32 kHz cycles */
#define SPM_CLK_SETTLE			(SPM_BASE + U(0x010))

/* What counts as an idle system: MASK_B bits take a request into account */
#define SPM_AP_STANDBY_CON		(SPM_BASE + U(0x014))
#define STANDBY_WFI_ALL_CPUS		BIT_32(0)
#define STANDBY_SSPM_MASK_B		BIT_32(22)
#define STANDBY_SRCCLKENI_MASK_B	BIT_32(24)
#define STANDBY_CONN_DDR_EN_DBC_EN	BIT_32(27)
#define STANDBY_CONN_MASK_B		BIT_32(28)
#define STANDBY_CONN_SRCCLKENA_SEL(x)	((x) << 30)

#define PCM_CON0			(SPM_BASE + U(0x018))
#define PCM_KICK			BIT_32(0)
#define PCM_IM_KICK			BIT_32(1)
#define PCM_CK_EN			BIT_32(2)
#define PCM_IM_SLEEP_EN			BIT_32(3)
#define PCM_SW_RESET			BIT_32(15)

#define PCM_CON1			(SPM_BASE + U(0x01c))
#define PCM_MIF_APB_EN			BIT_32(3)
#define PCM_TIMER_EN			BIT_32(5)
#define PCM_IM_NO_REPLACE		BIT_32(6)
#define PCM_WDT_EN			BIT_32(8)
#define PCM_WDT_WAKE_MODE		BIT_32(9)
#define PCM_SRAM_ISO_B			BIT_32(11)
#define PCM_EVENT_LOCK_EN		BIT_32(12)
#define PCM_INTERNAL_APB_EN		BIT_32(14)

/* Instruction memory: where the PCM fetches its code from */
#define PCM_IM_PTR			(SPM_BASE + U(0x020))
#define PCM_IM_LEN			(SPM_BASE + U(0x024))

/* Load a PCM register: its value, then a pulse of its LATCH bit */
#define PCM_REG_DATA_INI		(SPM_BASE + U(0x028))
#define PCM_PWR_IO_EN			(SPM_BASE + U(0x02c))
#define PCM_IO_EN(reg)			BIT_32(reg)
#define PCM_IO_LATCH(reg)		BIT_32(U(16) + (reg))

/* Timer and watchdog of the PCM, in 32 kHz ticks */
#define PCM_TIMER_VAL			(SPM_BASE + U(0x030))
#define PCM_WDT_VAL			(SPM_BASE + U(0x034))
#define PCM_WDT_MARGIN			(U(30) * U(32768))
#define PCM_TIMER_MAX			(UINT32_MAX - PCM_WDT_MARGIN)

#define PCM_EVENT_VECTOR(n)		(SPM_BASE + U(0x040) + ((n) * U(4)))

#define SPM_SWINT_CLR			(SPM_BASE + U(0x094))
#define SPM_SWINT_ALL			U(0x3ff)

/* Wakes the PCM; the PCM clears it */
#define SPM_CPU_WAKEUP_EVENT		(SPM_BASE + U(0x0b0))

#define SPM_IRQ_MASK			(SPM_BASE + U(0x0b4))
#define SPM_IRQ_STA			(SPM_BASE + U(0x158))
#define SPM_IRQ_TWAM			BIT_32(2)
#define SPM_IRQ_PCM_RETURN		BIT_32(3)	/* status only */
#define SPM_IRQ_AUX			(U(0x1ff) << 9)	/* mask only */

/* Resources that software keeps on */
#define SPM_SRC_REQ			(SPM_BASE + U(0x0b8))

/* Requests of the other masters that the PCM honours: MASK_B bits */
#define SPM_SRC_MASK			(SPM_BASE + U(0x0bc))
#define SRC_CSYSPWREQ_MASK		BIT_32(0)	/* set to ignore */
#define SRC_CONN_APSRC_INFRA_MASK_B	BIT_32(16)
#define SRC_CONN_INFRA_MASK_B		BIT_32(22)

#define SPM_SRC2_MASK			(SPM_BASE + U(0x0c0))
#define SPM_SRC3_MASK			(SPM_BASE + U(0x0e0))
#define DDREN_CONN_MASK_B		BIT_32(2)
#define DDREN_SSPM_MASK_B		BIT_32(3)

/* Set bits are not wake-up sources */
#define SPM_WAKEUP_EVENT_MASK		(SPM_BASE + U(0x0c4))
#define SPM_WAKEUP_EVENT_EXT_MASK	(SPM_BASE + U(0x0c8))

#define WAKE_PCM_TIMER			BIT_32(0)
#define WAKE_SSPM_WDT			BIT_32(1)
#define WAKE_KEYPAD			BIT_32(2)
#define WAKE_AP_WDT			BIT_32(3)
#define WAKE_CONN			BIT_32(5)
#define WAKE_EINT			BIT_32(6)
#define WAKE_CONN_WDT			BIT_32(7)
#define WAKE_SSPM			BIT_32(10)
#define WAKE_USB_CDSC			BIT_32(14)
#define WAKE_USB_POWERDWN		BIT_32(15)
#define WAKE_SYS_TIMER			BIT_32(16)
#define WAKE_EINT_SECURE		BIT_32(17)
#define WAKE_SEJ_WDT_GPT		BIT_32(27)

/* Debounce of the three DDR enable requests, in 26 MHz cycles */
#define SPM_DDR_EN_DBC_LEN		(SPM_BASE + U(0x0d8))
#define DDR_EN_DBC(x)			((x) | ((x) << 10) | ((x) << 20))

#define PCM_REG13_DATA			(SPM_BASE + U(0x134))
#define PCM_REG15_DATA			(SPM_BASE + U(0x13c))

#define PCM_FSM_STA			(SPM_BASE + U(0x178))
#define PCM_FSM_MASK			U(0x7fffff)
#define PCM_FSM_RESET			U(0x00048490)
#define PCM_FSM_IM_MASK			(U(0x7) << 7)
#define PCM_FSM_IM_READY		(U(0x4) << 7)

#define SPM_MAS_PAUSE_MASK_B		(SPM_BASE + U(0x408))
#define SPM_MAS_PAUSE2_MASK_B		(SPM_BASE + U(0x40c))

/* CPUs that have to be in WFI, a register each */
#define SPM_CPU_WFI_EN(cpu)		(SPM_BASE + U(0x530) + ((cpu) * U(4)))

/* Power controls of the CPU, and of its cluster, that resumes the system */
#define SPM_ROOT_CPUTOP_ADDR		(SPM_BASE + U(0x570))
#define SPM_ROOT_CORE_ADDR		(SPM_BASE + U(0x574))

/* Mailboxes and records of the firmware */
#define SPM_SW2SPM_MAILBOX_1		(SPM_BASE + U(0x5f0))
#define SPM_SW_FLAG			(SPM_BASE + U(0x600))
#define SPM_SW_DEBUG			(SPM_BASE + U(0x604))	/* steps done */
#define SPM_SW_WAKEUP_STA		(SPM_BASE + U(0x608))	/* what woke us */
#define SPM_SW_FLAG1			(SPM_BASE + U(0x610))
#define SPM_SW_26M_OFF_TIME		(SPM_BASE + U(0x630))	/* 32 kHz ticks */
#define SPM_SW_26M_OFF_TIME_1		(SPM_BASE + U(0x634))
#define SPM_SLEEP_TIME			(SPM_BASE + U(0x420))	/* 32 kHz ticks */

#define FLAG_DIS_VCORE_DVS		BIT_32(3)
#define FLAG_DIS_VCORE_DFS		BIT_32(4)
#define FLAG_DIS_ATF_ABORT		BIT_32(7)
#define FLAG_COMMON_SCENARIO		BIT_32(10)
#define FLAG_DIS_MMSYS_DVFS		BIT_32(15)
#define FLAG_SUSPEND			BIT_32(19)
#define FLAG1_DIS_MCDSR			BIT_32(6)

/* Vcore DVFS state that the PCM starts from */
#define SPM_SW_DVFS_STATE		(SPM_BASE + U(0x658))
#define SPM_DVFSRC_EVENT_MASK		(SPM_BASE + U(0x690))
#define SPM_DVFSRC_EVENT_SEL		(SPM_BASE + U(0x698))
#define SPM_DFS_LEVEL			(SPM_BASE + U(0x6b0))
#define SPM_DVS_LEVEL			(SPM_BASE + U(0x6b4))

#define SPM_SPARE_ACK_MASK		(SPM_BASE + U(0x6f4))
#define SPARE_ACK_MASK_B(n)		BIT_32(n)

/* Wait for CONNSYS to see its DRAM acknowledges: cycles, or not at all */
#define SPM_CONN_ACK_WAIT		(SPM_BASE + U(0x6fc))
#define CONN_ACK_WAIT(x)		((x) | ((x) << 8) | ((x) << 16))
#define CONN_ACK_WAIT_OFF		(U(0x7) << 24)

/* PMIC writes that the PCM sends by number: address, then value */
#define SPM_PMIC_CMD(n)			(SPM_BASE + U(0x710) + ((n) * U(4)))

#define SPM_PC_TRACE_CON		(SPM_BASE + U(0x8c0))
#define PC_TRACE_OFFSET(x)		(x)
#define PC_TRACE_HW_EN			BIT_32(16)

#endif /* SPM_REG_H */
