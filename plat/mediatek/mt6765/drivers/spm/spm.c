/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * System Power Manager (SPM).
 *
 * The SPM is a small microcontroller, the PCM, next to the power, clock and
 * wake-up controls of the SoC. Its firmware (spm_fw.c) carries out what takes
 * the CPUs or the DRAM away: system suspend (spm_suspend.c) and changes of the
 * core voltage and DRAM frequency (spm_vcorefs.c).
 *
 * The firmware starts once and never returns. It runs the "common" scenario,
 * in which it only serves voltage and frequency changes. To make it do
 * something else, BL31 describes a scenario in the SPM's registers, then
 * signals the PCM with a CPU wake-up event. The firmware goes back to the
 * common scenario on its own.
 */

#include <assert.h>
#include <errno.h>
#include <stdint.h>

#include <common/debug.h>
#include <drivers/delay_timer.h>
#include <lib/mmio.h>
#include <lib/spinlock.h>

#include <platform_def.h>
#include <spm.h>
#include <spm_fw.h>
#include <spm_reg.h>

#define FETCH_TIMEOUT_US		U(10000)

/* PMIC registers that the firmware writes */
#define MT6357_TOP_SPI_CON0		U(0x0448)
#define MT6357_BUCK_VPROC_CON0		U(0x1488)
#define MT6357_BUCK_VCORE_ELR0		U(0x152a)
#define MT6357_VCORE_VPROC_ANA_CON0	U(0x170e)
#define MT6357_LDO_VSRAM_PROC_CON0	U(0x19b2)

/* Vcore: 518.75 mV and up, in 127 steps of 6.25 mV */
#define VCORE_MIN_UV			U(518750)
#define VCORE_STEP_UV			U(6250)
#define VCORE_MAX_UV			(VCORE_MIN_UV + (U(127) * VCORE_STEP_UV))
#define VCORE_SEL(uv)			(((uv) - VCORE_MIN_UV + \
					  VCORE_STEP_UV - U(1)) / VCORE_STEP_UV)

/* The writes, by the number under which the firmware knows them */
static const struct {
	uint16_t reg;
	uint16_t val;
} pmic_cmds[] = {
	/* Vcore levels, see spm_set_vcore_cmd() */
	[0] = { MT6357_BUCK_VCORE_ELR0, VCORE_SEL(800000U) },
	[1] = { MT6357_BUCK_VCORE_ELR0, VCORE_SEL(750000U) },
	[2] = { MT6357_BUCK_VCORE_ELR0, VCORE_SEL(700000U) },
	[3] = { MT6357_BUCK_VCORE_ELR0, VCORE_SEL(700000U) },
	[4] = { MT6357_BUCK_VCORE_ELR0, VCORE_SEL(650000U) },
	[5] = { MT6357_VCORE_VPROC_ANA_CON0, 0x78U },
	/* SPI pads of the PMIC: low power, normal */
	[6] = { MT6357_TOP_SPI_CON0, 1U },
	[7] = { MT6357_TOP_SPI_CON0, 0U },
	/* CPU supply and CPU SRAM supply: low power, normal */
	[8] = { MT6357_BUCK_VPROC_CON0, 3U },
	[9] = { MT6357_BUCK_VPROC_CON0, 1U },
	[10] = { MT6357_LDO_VSRAM_PROC_CON0, 3U },
	[11] = { MT6357_LDO_VSRAM_PROC_CON0, 1U },
	/* CPU supply and CPU SRAM supply: off, on */
	[12] = { MT6357_BUCK_VPROC_CON0, 0U },
	[13] = { MT6357_BUCK_VPROC_CON0, 1U },
	[14] = { MT6357_LDO_VSRAM_PROC_CON0, 0U },
	[15] = { MT6357_LDO_VSRAM_PROC_CON0, 1U },
};

static const struct spm_scenario common_scenario = {
	.flags = FLAG_COMMON_SCENARIO,
	.flags1 = FLAG1_DIS_MCDSR,
	.standby = STANDBY_WFI_ALL_CPUS | STANDBY_CONN_SRCCLKENA_SEL(1U),
	.wake_sources = WAKE_PCM_TIMER,
	.wake_ext_sources = UINT32_MAX,
};

/*
 * Flags that keep the firmware from scaling the core voltage and the DRAM
 * frequency, in every scenario: set until the OS starts the DVFSRC, without
 * whose levels there is nothing to scale to.
 */
static uint32_t dvfs_flags = FLAG_DIS_VCORE_DVS | FLAG_DIS_VCORE_DFS |
			     FLAG_DIS_MMSYS_DVFS;

static spinlock_t spm_lock;
static struct spm_fw fw;

/* Not for system suspend: it runs with the data cache off, on the last CPU */
void spm_lock_get(void)
{
	spin_lock(&spm_lock);
}

void spm_lock_release(void)
{
	spin_unlock(&spm_lock);
}

bool spm_running(void)
{
	return fw.words != 0U;
}

uint32_t spm_vcore_dvfs_flags(void)
{
	return dvfs_flags & (FLAG_DIS_VCORE_DVS | FLAG_DIS_VCORE_DFS);
}

/* Set the voltage of one of the Vcore commands */
void spm_set_vcore_cmd(unsigned int cmd, uint32_t uv)
{
	assert(cmd < ARRAY_SIZE(pmic_cmds));
	assert(pmic_cmds[cmd].reg == MT6357_BUCK_VCORE_ELR0);
	assert((uv >= VCORE_MIN_UV) && (uv <= VCORE_MAX_UV));

	mmio_write_32(SPM_PMIC_CMD(cmd),
		      ((uint32_t)MT6357_BUCK_VCORE_ELR0 << 16) |
		      VCORE_SEL(uv));
}

static void write_scenario(const struct spm_scenario *scenario,
			   uint32_t extra_flags)
{
	unsigned int cpu;

	mmio_write_32(SPM_AP_STANDBY_CON, scenario->standby);
	mmio_write_32(SPM_SRC_REQ, 0U);
	mmio_write_32(SPM_SRC_MASK, scenario->src_mask);
	mmio_write_32(SPM_SRC2_MASK, scenario->src2_mask);
	mmio_write_32(SPM_SRC3_MASK, scenario->src3_mask);
	mmio_write_32(SPM_WAKEUP_EVENT_MASK, ~scenario->wake_sources);
	mmio_write_32(SPM_WAKEUP_EVENT_EXT_MASK, ~scenario->wake_ext_sources);

	for (cpu = 0U; cpu < PLATFORM_CORE_COUNT; cpu++) {
		mmio_write_32(SPM_CPU_WFI_EN(cpu),
			      scenario->all_cpus_in_wfi ? 1U : 0U);
	}

	mmio_write_32(SPM_SW_FLAG, scenario->flags | extra_flags);
	mmio_write_32(SPM_SW_FLAG1, scenario->flags1);
}

/* Describe a scenario to the running firmware, then have it take it up */
void spm_enter_scenario(const struct spm_scenario *scenario,
			uint32_t extra_flags)
{
	write_scenario(scenario, extra_flags);

	/* Where the firmware reports a failed assertion */
	mmio_write_32(PCM_REG_DATA_INI, 0U);
	mmio_write_32(SPM_SW2SPM_MAILBOX_1, 1U);
	mmio_write_32(SPM_CPU_WAKEUP_EVENT, 1U);
}

static int pcm_reset(void)
{
	uint32_t state;

	mmio_write_32(PCM_CON0, SPM_KEY | PCM_CK_EN | PCM_SW_RESET);
	mmio_write_32(PCM_CON0, SPM_KEY | PCM_CK_EN);

	state = mmio_read_32(PCM_FSM_STA);
	if ((state & PCM_FSM_MASK) != PCM_FSM_RESET) {
		ERROR("SPM: the PCM does not reset (0x%x)\n", state);
		return -EIO;
	}

	return 0;
}

/* Preset a register of the PCM, which must be stopped */
static void pcm_load_register(unsigned int reg, uint32_t val)
{
	mmio_write_32(PCM_REG_DATA_INI, val);
	mmio_write_32(PCM_PWR_IO_EN, PCM_IO_LATCH(reg));
	mmio_write_32(PCM_PWR_IO_EN, 0U);
}

/* Give a start pulse to the code fetch or to the PCM */
static void pcm_pulse(uint32_t kick)
{
	mmio_write_32(PCM_CON0, SPM_KEY | PCM_CK_EN | PCM_IM_SLEEP_EN | kick);
	mmio_write_32(PCM_CON0, SPM_KEY | PCM_CK_EN | PCM_IM_SLEEP_EN);
}

static bool pcm_code_ready(void)
{
	return (mmio_read_32(PCM_FSM_STA) & PCM_FSM_IM_MASK) ==
	       PCM_FSM_IM_READY;
}

/* Run the firmware from its start, in the common scenario */
static int pcm_run(const struct spm_fw *code)
{
	uint64_t timeout;
	unsigned int i;

	/* The Vcore and DRAM levels that the preloader left: the top ones */
	mmio_write_32(SPM_DVS_LEVEL, BIT_32(18) | BIT_32(3));
	mmio_write_32(SPM_DFS_LEVEL, BIT_32(2));
	mmio_write_32(SPM_SW_DVFS_STATE, BIT_32(31) | BIT_32(13));
	mmio_write_32(SPM_DVFSRC_EVENT_MASK, U(0x1ffff));
	mmio_write_32(SPM_DVFSRC_EVENT_SEL, 0U);

	/* Take the power controls (r0, r7) from the PCM while it restarts */
	mmio_write_32(PCM_PWR_IO_EN, 0U);
	if (pcm_reset() != 0) {
		return -EIO;
	}

	mmio_write_32(PCM_CON1, SPM_KEY | PCM_MIF_APB_EN | PCM_SRAM_ISO_B |
				PCM_EVENT_LOCK_EN | PCM_INTERNAL_APB_EN |
				(code->replaces_itself ? 0U :
							 PCM_IM_NO_REPLACE));
	mmio_write_32(PCM_IM_PTR, SPM_FW_BASE);
	mmio_write_32(PCM_IM_LEN, code->words - 1U);
	pcm_pulse(PCM_IM_KICK);

	pcm_load_register(0U, mmio_read_32(SPM_POWER_ON_VAL0));
	pcm_load_register(7U, mmio_read_32(SPM_POWER_ON_VAL1));

	for (i = 0U; i < SPM_FW_VECTORS; i++) {
		mmio_write_32(PCM_EVENT_VECTOR(i), code->vectors[i]);
	}

	mmio_write_32(PCM_TIMER_VAL, PCM_TIMER_MAX);
	mmio_setbits_32(PCM_CON1, SPM_KEY | PCM_TIMER_EN);
	mmio_write_32(SPM_IRQ_MASK, SPM_IRQ_TWAM | SPM_IRQ_AUX);
	mmio_write_32(SPM_MAS_PAUSE_MASK_B, UINT32_MAX);
	mmio_write_32(SPM_MAS_PAUSE2_MASK_B, UINT32_MAX);
	mmio_write_32(PCM_REG_DATA_INI, 0U);
	write_scenario(&common_scenario, dvfs_flags);

	timeout = timeout_init_us(FETCH_TIMEOUT_US);
	while (!pcm_code_ready()) {
		if (timeout_elapsed(timeout) && !pcm_code_ready()) {
			ERROR("SPM: the PCM cannot fetch its code\n");
			return -ETIMEDOUT;
		}
	}

	/* From here on, r0 and r7 drive the power controls */
	mmio_write_32(PCM_PWR_IO_EN, PCM_IO_EN(0) | PCM_IO_EN(7));
	pcm_pulse(PCM_KICK);

	return 0;
}

/* Start the PCM on a firmware that is in SPM_FW_BASE */
int spm_start(const struct spm_fw *new_fw)
{
	int ret;

	spm_lock_get();
	ret = pcm_run(new_fw);
	if (ret == 0) {
		fw = *new_fw;
	}
	spm_lock_release();

	return ret;
}

/*
 * Let the firmware scale the core voltage and the DRAM frequency. Called with
 * the lock held.
 */
int spm_set_vcore_dvfs(bool scale_vcore, bool scale_dram)
{
	assert(spm_running());

	dvfs_flags = (scale_vcore ? 0U : FLAG_DIS_VCORE_DVS) |
		     (scale_dram ? 0U : FLAG_DIS_VCORE_DFS);

	/* The program counter of a PCM that runs is never 0 */
	if (mmio_read_32(PCM_REG15_DATA) == 0U) {
		WARN("SPM: the PCM stopped, starting it again\n");
		return pcm_run(&fw);
	}

	spm_enter_scenario(&common_scenario, dvfs_flags);

	return 0;
}

/* Bring the SPM from the preloader's state to a stopped PCM */
void spm_init(void)
{
	unsigned int i;

	mmio_write_32(SPM_POWERON_CONFIG_EN, SPM_KEY | BCLK_CG_EN |
					     MD_BCLK_CG_EN);

	mmio_write_32(PCM_PWR_IO_EN, 0U);
	(void)pcm_reset();
	mmio_write_32(PCM_CON0, SPM_KEY | PCM_CK_EN | PCM_IM_SLEEP_EN);
	mmio_write_32(PCM_CON1, SPM_KEY | PCM_MIF_APB_EN | PCM_SRAM_ISO_B |
				PCM_EVENT_LOCK_EN | PCM_INTERNAL_APB_EN);

	mmio_write_32(SPM_POWER_ON_VAL1, POWER_ON_VAL1_RESET);
	pcm_load_register(7U, POWER_ON_VAL1_RESET);

	/* The firmware switches the 26 MHz clock through SRCLKENA0 */
	mmio_setbits_32(SPM_CLK_CON, SYSCLK1_EN_CTRL(3U) | SPM_LOCK_INFRA_DCM |
				     EXT_SRCCLKEN_MASK(1U) | CLKSQ1_SEL_CTRL |
				     SRCLKEN0_EN | SYSCLK1_SRC_MASK_B(0x10U) |
				     SCP_SRCLKEN_MASK_B);

	/* No wake-up source and no interrupt until a scenario needs them */
	mmio_write_32(SPM_WAKEUP_EVENT_MASK, UINT32_MAX);
	mmio_write_32(SPM_IRQ_MASK, SPM_IRQ_TWAM | SPM_IRQ_AUX);
	mmio_write_32(SPM_IRQ_STA, SPM_IRQ_TWAM | SPM_IRQ_PCM_RETURN);
	mmio_write_32(SPM_SWINT_CLR, SPM_SWINT_ALL);

	mmio_write_32(SPM_DDR_EN_DBC_LEN, DDR_EN_DBC(U(0x154)));
	mmio_clrsetbits_32(SPM_SPARE_ACK_MASK, SPARE_ACK_MASK_B(1),
			   SPARE_ACK_MASK_B(0));

	/* Latch the program counter for the next boot if a watchdog bites */
	mmio_write_32(SPM_PC_TRACE_CON, PC_TRACE_OFFSET(U(8)) |
					PC_TRACE_HW_EN);

	for (i = 0U; i < ARRAY_SIZE(pmic_cmds); i++) {
		mmio_write_32(SPM_PMIC_CMD(i),
			      ((uint32_t)pmic_cmds[i].reg << 16) |
			      pmic_cmds[i].val);
	}
}
