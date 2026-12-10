/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * System Power Manager (SPM).
 *
 * The SPM runs the system low power scenarios (suspend, SoC idle) on its PCM
 * microcontroller. MediaTek ships the PCM firmware in the "spmfw" partition,
 * one image per DRAM type. BL33 hands the partition payload to BL31, which
 * copies the image for this unit's DRAM into protected memory and starts the
 * PCM on it. The firmware then keeps running: each scenario only programs
 * the SPM and sends the PCM a CPU wake-up event, as MediaTek's BL31 does with
 * SPM_FW_NO_RESUME.
 *
 * Ported from MediaTek's BL31 for MT6765 (drivers/spm).
 */

#include <assert.h>
#include <errno.h>
#include <string.h>

#include <arch_helpers.h>
#include <common/debug.h>
#include <drivers/delay_timer.h>
#include <lib/mmio.h>
#include <lib/spinlock.h>
#include <lib/xlat_tables/xlat_tables_v2.h>

#include <mtk_sip_svc.h>
#include <platform_def.h>
#include <spm.h>
#include <spm_reg.h>

/* "spmfw" partition payload: a list of images, each behind this header */
#define SPM_FW_MAGIC			U(0x53504d32)
#define SPM_FW_HDR_MAGIC		U(0)
#define SPM_FW_HDR_SIZE			U(4)
#define SPM_FW_HDR_NAME			U(8)
#define SPM_FW_NAME_LEN			U(58)
#define SPM_FW_HDR_LEN			(SPM_FW_HDR_NAME + SPM_FW_NAME_LEN)

/*
 * Image: u16 number of 32-bit words of PCM code, the code, then the tail of
 * MediaTek's struct pcm_desc and a version string.
 */
#define SPM_FW_DESC_LEN			U(72)
#define SPM_FW_VERSION_LEN		U(64)

#define SPM_PAYLOAD_MAX_SIZE		U(0x10000)
#define SPM_IM_READY_TIMEOUT_US		U(10000)

struct pcm_desc {
	uint16_t size;			/* words of code fetched by the IM */
	uint8_t sess;
	uint8_t replace;
	uint16_t addr_2nd;
	uint16_t reserved;
	uint32_t vec[16];
};

CASSERT(sizeof(struct pcm_desc) == SPM_FW_DESC_LEN, assert_pcm_desc_size);

/*
 * Firmware images by index, in the order of the vendor kernel's SPMFW_*
 * indices (SPM_ARGS_SPMFW_IDX). LPDDR4 uses on-die termination ("term").
 */
static const struct {
	uint32_t dram_type;
	uint32_t data_rate;		/* 0: any */
	const char *name;
} spm_fw_images[] = {
	{ SPM_DRAM_TYPE_LPDDR4, 3200U, "pcm_allinone_lp4_term_3200.bin" },
	{ SPM_DRAM_TYPE_LPDDR4X, 3200U, "pcm_allinone_lp4_3200.bin" },
	{ SPM_DRAM_TYPE_LPDDR3, 0U, "pcm_allinone_lp3_1866.bin" },
	{ SPM_DRAM_TYPE_LPDDR4, 2400U, "pcm_allinone_lp4_term_2400.bin" },
	{ SPM_DRAM_TYPE_LPDDR4X, 2400U, "pcm_allinone_lp4_2400.bin" },
};

/* PMIC wrapper commands the PCM issues, MT6357 register and value */
#define MT6357_BUCK_VCORE_ELR0		U(0x152a)
#define MT6357_VCORE_VPROC_ANA_CON0	U(0x170e)
#define MT6357_TOP_SPI_CON0		U(0x0448)
#define MT6357_BUCK_VPROC_CON0		U(0x1488)
#define MT6357_LDO_VSRAM_PROC_CON0	U(0x19b2)

/* Vcore selector: 518.75 mV + n * 6.25 mV, rounded up, 7 bits */
#define MT6357_VCORE_MIN_UV		U(518750)
#define MT6357_VCORE_MAX_UV		(MT6357_VCORE_MIN_UV + (U(127) * U(6250)))
#define MT6357_VCORE_SEL(uv)		(((uv) - MT6357_VCORE_MIN_UV + U(6249)) / \
					 U(6250))

static const struct {
	uint16_t addr;
	uint16_t wdata;
} spm_pmic_wrap_cmds[] = {
	{ MT6357_BUCK_VCORE_ELR0, MT6357_VCORE_SEL(800000U) },
	{ MT6357_BUCK_VCORE_ELR0, MT6357_VCORE_SEL(750000U) },
	{ MT6357_BUCK_VCORE_ELR0, MT6357_VCORE_SEL(700000U) },
	{ MT6357_BUCK_VCORE_ELR0, MT6357_VCORE_SEL(700000U) },
	{ MT6357_BUCK_VCORE_ELR0, MT6357_VCORE_SEL(650000U) },
	{ MT6357_VCORE_VPROC_ANA_CON0, 0x78U },
	{ MT6357_TOP_SPI_CON0, 1U },
	{ MT6357_TOP_SPI_CON0, 0U },
	{ MT6357_BUCK_VPROC_CON0, 3U },
	{ MT6357_BUCK_VPROC_CON0, 1U },
	{ MT6357_LDO_VSRAM_PROC_CON0, 3U },
	{ MT6357_LDO_VSRAM_PROC_CON0, 1U },
	{ MT6357_BUCK_VPROC_CON0, 0U },
	{ MT6357_BUCK_VPROC_CON0, 1U },
	{ MT6357_LDO_VSRAM_PROC_CON0, 0U },
	{ MT6357_LDO_VSRAM_PROC_CON0, 1U },
};

/*
 * Scenario the PCM runs between low power requests, MediaTek's "vcorefs"
 * one. Vcore DVFS stays disabled until the OS DVFSRC driver starts it (see
 * spm_vcorefs.c).
 */
static struct pwr_ctrl spm_common_ctrl = {
	.pcm_flags = SPM_FLAG_RUN_COMMON_SCENARIO | SPM_FLAG_DIS_VCORE_DVS |
		     SPM_FLAG_DIS_VCORE_DFS | SPM_FLAG_DISABLE_MMSYS_DVFS,
	.pcm_flags1 = SPM_FLAG1_DISABLE_MCDSR,
	.wake_src = WAKE_SRC_R12_PCM_TIMER,
	.ap_standby_con = BIT_32(0) | (U(1) << 30),
	.wakeup_event_mask = U(0xfffffffe),
};

static spinlock_t spm_lock;
static spinlock_t spm_fw_load_lock;
static bool spm_fw_window_open = true;
static bool spm_fw_loaded;
static int spm_fw_idx = -1;
static struct pcm_desc spm_pcm_desc;

void spm_lock_get(void)
{
	spin_lock(&spm_lock);
}

void spm_lock_release(void)
{
	spin_unlock(&spm_lock);
}

void spm_set_dram_info(uint32_t dram_type, uint32_t data_rate)
{
	unsigned int i;

	for (i = 0U; i < ARRAY_SIZE(spm_fw_images); i++) {
		if ((spm_fw_images[i].dram_type == dram_type) &&
		    ((spm_fw_images[i].data_rate == 0U) ||
		     (spm_fw_images[i].data_rate == data_rate))) {
			spm_fw_idx = (int)i;
			return;
		}
	}

	WARN("SPM: no firmware for DRAM type %u at %u Mbps\n",
	     dram_type, data_rate);
}

int spm_fw_index(void)
{
	return spm_fw_idx;
}

uint32_t spm_dram_type(void)
{
	assert(spm_fw_idx >= 0);

	return spm_fw_images[spm_fw_idx].dram_type;
}

uint32_t spm_fw_status(void)
{
	if (!spm_fw_loaded) {
		return SPM_FW_STATUS_NOT_LOADED;
	}

	return (mmio_read_32(PCM_REG15_DATA) != 0U) ? SPM_FW_STATUS_RUNNING :
						     SPM_FW_STATUS_LOADED;
}

uint32_t spm_common_pcm_flags(void)
{
	return spm_common_ctrl.pcm_flags;
}

void spm_set_vcore_cmd(unsigned int cmd, uint32_t uv)
{
	assert(cmd < ARRAY_SIZE(spm_pmic_wrap_cmds));
	assert(spm_pmic_wrap_cmds[cmd].addr == MT6357_BUCK_VCORE_ELR0);
	assert((uv >= MT6357_VCORE_MIN_UV) && (uv <= MT6357_VCORE_MAX_UV));

	mmio_write_32(SPM_DVFS_CMD(cmd),
		      ((uint32_t)MT6357_BUCK_VCORE_ELR0 << 16) |
		      MT6357_VCORE_SEL(uv));
}

void spm_set_cpu_status(unsigned int cpu)
{
	unsigned int core = cpu % PLATFORM_MAX_CPUS_PER_CLUSTER;

	assert(cpu < PLATFORM_CORE_COUNT);

	if (cpu < PLATFORM_MAX_CPUS_PER_CLUSTER) {
		mmio_write_32(ROOT_CPUTOP_ADDR, MP0_CPUTOP_PWR_CON);
		mmio_write_32(ROOT_CORE_ADDR, MP0_CPU0_PWR_CON + (core * 4U));
	} else {
		mmio_write_32(ROOT_CPUTOP_ADDR, MP1_CPUTOP_PWR_CON);
		mmio_write_32(ROOT_CORE_ADDR, MP1_CPU0_PWR_CON + (core * 4U));
	}
}

void spm_set_power_control(const struct pwr_ctrl *pwrctrl)
{
	unsigned int cpu;

	mmio_write_32(SPM_AP_STANDBY_CON, pwrctrl->ap_standby_con);

	/* SPM to CONNSYS acknowledge wait, if CONNSYS or the modem count */
	if ((pwrctrl->ap_standby_con & (BIT_32(20) | BIT_32(28))) != 0U) {
		mmio_write_32(SPM2CONN_ACK_WAIT_CYCLE,
			      SPM2CONN_ACK_WAIT_CYCLE_VALUE);
	}

	mmio_write_32(SPM_SRC_REQ, pwrctrl->src_req);
	mmio_write_32(SPM_SRC_MASK, pwrctrl->src_mask);
	mmio_write_32(SPM_SRC2_MASK, pwrctrl->src2_mask);
	mmio_write_32(SPM_WAKEUP_EVENT_MASK, pwrctrl->wakeup_event_mask);
	mmio_write_32(SPM_WAKEUP_EVENT_EXT_MASK,
		      pwrctrl->wakeup_event_ext_mask);
	mmio_write_32(SPM_SRC3_MASK, pwrctrl->src3_mask);

	for (cpu = 0U; cpu < PLATFORM_CORE_COUNT; cpu++) {
		mmio_write_32(SPM_CPU_WFI_EN(cpu),
			      (pwrctrl->wfi_en >> cpu) & 1U);
	}
}

void spm_set_wakeup_event(const struct pwr_ctrl *pwrctrl)
{
	uint32_t mask;

	mmio_write_32(PCM_TIMER_VAL, (pwrctrl->timer_val != 0U) ?
				     pwrctrl->timer_val : PCM_TIMER_MAX);
	mmio_setbits_32(PCM_CON1, SPM_REGWR_CFG_KEY | PCM_TIMER_EN);

	mask = pwrctrl->wake_src;
	if ((pwrctrl->src_mask & CSYSPWREQ_MASK) != 0U) {
		mask &= ~WAKE_SRC_R12_CSYSPWREQ_B;
	}
	mmio_write_32(SPM_WAKEUP_EVENT_MASK, ~mask);

	/* Unmask the SPM interrupts, keeping the TWAM setting */
	mmio_write_32(SPM_IRQ_MASK, (mmio_read_32(SPM_IRQ_MASK) & ISRM_TWAM) |
				    ISRM_RET_IRQ_AUX);
}

void spm_set_pcm_flags(const struct pwr_ctrl *pwrctrl)
{
	mmio_write_32(SPM_SW_FLAG, pwrctrl->pcm_flags);
	mmio_write_32(SPM_SW_RSV_2, pwrctrl->pcm_flags1);
}

/* Resources that the kernel asks to keep on during the scenario */
#define SPM_RESOURCE_MAINPLL		BIT_32(0)
#define SPM_RESOURCE_DRAM		BIT_32(1)
#define SPM_RESOURCE_CK_26M		BIT_32(2)

void spm_src_req_update(const struct pwr_ctrl *pwrctrl,
			uint32_t resource_usage)
{
	uint32_t req = pwrctrl->src_req;

	if ((resource_usage & SPM_RESOURCE_DRAM) != 0U) {
		req |= SPM_APSRC_REQ | SPM_DDREN_REQ;
	}
	if ((resource_usage & SPM_RESOURCE_MAINPLL) != 0U) {
		req |= SPM_VRF18_REQ | SPM_INFRA_REQ;
	}
	if ((resource_usage & SPM_RESOURCE_CK_26M) != 0U) {
		req |= SPM_F26M_REQ;
	}

	mmio_write_32(SPM_SRC_REQ, req);
}

void spm_set_pcm_wdt(bool enable)
{
	uint32_t con1;

	if (!enable) {
		mmio_clrsetbits_32(PCM_CON1, PCM_WDT_EN, SPM_REGWR_CFG_KEY);
		return;
	}

	/* Normal mode: the PCM watchdog resets the system when it expires */
	con1 = mmio_read_32(PCM_CON1) & ~PCM_WDT_WAKE_MODE;
	mmio_write_32(PCM_CON1, SPM_REGWR_CFG_KEY | con1);

	if (mmio_read_32(PCM_TIMER_VAL) > PCM_TIMER_MAX) {
		mmio_write_32(PCM_TIMER_VAL, PCM_TIMER_MAX);
	}
	mmio_write_32(PCM_WDT_VAL, mmio_read_32(PCM_TIMER_VAL) +
				   PCM_WDT_TIMEOUT);
	mmio_write_32(PCM_CON1, SPM_REGWR_CFG_KEY | con1 | PCM_WDT_EN);
}

void spm_send_cpu_wakeup_event(void)
{
	/* Clear the PCM assert address */
	mmio_write_32(PCM_REG_DATA_INI, 0U);
	/* Needed by firmware 4.6 and later, per MediaTek's BL31 */
	mmio_write_32(SW2SPM_MAILBOX_1, 1U);
	/* Cleared by the PCM */
	mmio_write_32(SPM_CPU_WAKEUP_EVENT, 1U);
}

void spm_get_wakeup_status(struct wake_status *wakesta)
{
	wakesta->assert_pc = mmio_read_32(PCM_REG_DATA_INI);
	wakesta->r12 = mmio_read_32(SPM_SW_RSV_0);
	wakesta->r12_ext = mmio_read_32(PCM_REG12_EXT_DATA);
	wakesta->raw_sta = mmio_read_32(SPM_WAKEUP_STA);
	wakesta->raw_ext_sta = mmio_read_32(SPM_WAKEUP_EXT_STA);
	wakesta->wake_misc = mmio_read_32(SPM_BSI_D0_SR);
	wakesta->timer_out = mmio_read_32(SPM_BSI_D1_SR);
	wakesta->r13 = mmio_read_32(PCM_REG13_DATA);
	wakesta->idle_sta = mmio_read_32(SUBSYS_IDLE_STA);
	wakesta->req_sta = mmio_read_32(SRC_REQ_STA);
	wakesta->debug_flag = mmio_read_32(SPM_SW_DEBUG);
	wakesta->debug_flag1 = mmio_read_32(WDT_LATCH_SPARE0_FIX);
	wakesta->event_reg = mmio_read_32(SPM_BSI_D2_SR);
	wakesta->isr = mmio_read_32(SPM_IRQ_STA);
}

void spm_clean_after_wakeup(void)
{
	/*
	 * Keep the wake-up events in SPM_SW_RSV_0 for the OS, which reads them
	 * there to replay edge triggered interrupts.
	 */
	mmio_write_32(SPM_SW_RSV_0, mmio_read_32(SPM_WAKEUP_STA) |
				    mmio_read_32(SPM_SW_RSV_0));
	mmio_write_32(SPM_CPU_WAKEUP_EVENT, 0U);
	mmio_write_32(SPM_WAKEUP_EVENT_MASK, ~0U);
	mmio_setbits_32(SPM_IRQ_MASK, ISRM_ALL_EXC_TWAM);
	mmio_write_32(SPM_IRQ_STA, ISRC_ALL_EXC_TWAM);
	mmio_write_32(SPM_SWINT_CLR, PCM_SW_INT_ALL);
	mmio_write_32(SPM2CONN_ACK_WAIT_CYCLE, SPM2CONN_ACK_WAIT_MASK_VALUE);
}

void spm_output_wake_reason(const struct wake_status *wakesta,
			    const char *scenario)
{
	if (wakesta->assert_pc != 0U) {
		ERROR("SPM: %s: PCM assert at %u, r13 = 0x%x, debug = 0x%x\n",
		      scenario, wakesta->assert_pc, wakesta->r13,
		      wakesta->debug_flag);
		return;
	}

	INFO("SPM: %s: r12 = 0x%x, misc = 0x%x, timer_out = %u\n",
	     scenario, wakesta->r12, wakesta->wake_misc, wakesta->timer_out);
	INFO("SPM: r13 = 0x%x, debug = 0x%x 0x%x, isr = 0x%x\n",
	     wakesta->r13, wakesta->debug_flag, wakesta->debug_flag1,
	     wakesta->isr);
}

void spm_irq0_handler(uint32_t isr)
{
	spm_lock_get();
	mmio_setbits_32(SPM_IRQ_MASK, ISRM_ALL_EXC_TWAM);
	mmio_write_32(SPM_IRQ_STA, isr);
	mmio_write_32(SPM_SWINT_CLR, PCM_SW_INT0);
	spm_lock_release();
}

void spm_ap_mdsrc_req(bool enable)
{
	spm_lock_get();
	if (enable) {
		mmio_setbits_32(AP_MDSRC_REQ, AP_MDSMSRC_REQ);
	} else {
		mmio_clrbits_32(AP_MDSRC_REQ, AP_MDSMSRC_REQ);
	}
	spm_lock_release();
}

static int spm_reset_and_init_pcm(void)
{
	uint32_t con1;

	/* Release r0/r7 and stop the PCM timer */
	mmio_write_32(PCM_PWR_IO_EN, 0U);
	mmio_clrsetbits_32(PCM_CON1, PCM_TIMER_EN, SPM_REGWR_CFG_KEY);

	mmio_write_32(PCM_CON0, SPM_REGWR_CFG_KEY | PCM_CK_EN | PCM_SW_RESET);
	mmio_write_32(PCM_CON0, SPM_REGWR_CFG_KEY | PCM_CK_EN);
	if ((mmio_read_32(PCM_FSM_STA) & PCM_FSM_STA_MASK) !=
	    PCM_FSM_STA_DEF) {
		ERROR("SPM: PCM reset failed (0x%x)\n",
		      mmio_read_32(PCM_FSM_STA));
		return -EIO;
	}

	/* Event vectors disabled, keep the PCM watchdog mode */
	mmio_write_32(PCM_CON0, SPM_REGWR_CFG_KEY | PCM_CK_EN |
				EN_IM_SLEEP_DVS);
	con1 = mmio_read_32(PCM_CON1) & PCM_WDT_WAKE_MODE;
	mmio_write_32(PCM_CON1, con1 | SPM_REGWR_CFG_KEY | EVENT_LOCK_EN |
				SPM_SRAM_ISOINT_B |
				((spm_pcm_desc.replace != 0U) ? 0U :
								IM_NONRP_EN) |
				MIF_APBEN | SCP_APB_INTERNAL_EN);

	return 0;
}

static void spm_kick_im_to_fetch(void)
{
	uint32_t con0;

	mmio_write_32(PCM_IM_PTR, SPM_FW_BASE);
	mmio_write_32(PCM_IM_LEN, spm_pcm_desc.size - 1U);

	con0 = mmio_read_32(PCM_CON0) & ~(IM_KICK_L | PCM_KICK_L);
	mmio_write_32(PCM_CON0, con0 | SPM_REGWR_CFG_KEY | PCM_CK_EN |
				IM_KICK_L);
	mmio_write_32(PCM_CON0, con0 | SPM_REGWR_CFG_KEY | PCM_CK_EN);
}

static void spm_init_pcm_register(void)
{
	/* r0 from SPM_POWER_ON_VAL0, r7 from SPM_POWER_ON_VAL1 */
	mmio_write_32(PCM_REG_DATA_INI, mmio_read_32(SPM_POWER_ON_VAL0));
	mmio_write_32(PCM_PWR_IO_EN, PCM_RF_SYNC_R0);
	mmio_write_32(PCM_PWR_IO_EN, 0U);

	mmio_write_32(PCM_REG_DATA_INI, mmio_read_32(SPM_POWER_ON_VAL1));
	mmio_write_32(PCM_PWR_IO_EN, PCM_RF_SYNC_R7);
	mmio_write_32(PCM_PWR_IO_EN, 0U);
}

static int spm_kick_pcm_to_run(const struct pwr_ctrl *pwrctrl)
{
	uint64_t timeout;
	uint32_t con0;

	mmio_write_32(SPM_MAS_PAUSE_MASK_B, ~0U);
	mmio_write_32(SPM_MAS_PAUSE2_MASK_B, ~0U);
	mmio_write_32(PCM_REG_DATA_INI, 0U);
	spm_set_pcm_flags(pwrctrl);

	/* Let r0 and r7 control the power */
	mmio_write_32(PCM_PWR_IO_EN, PCM_PWRIO_EN_R0 | PCM_PWRIO_EN_R7);

	timeout = timeout_init_us(SPM_IM_READY_TIMEOUT_US);
	while ((mmio_read_32(PCM_FSM_STA) & PCM_FSM_IM_STATE_MASK) !=
	       PCM_FSM_IM_STATE_READY) {
		if (timeout_elapsed(timeout)) {
			ERROR("SPM: PCM code fetch timed out\n");
			return -ETIMEDOUT;
		}
	}

	con0 = mmio_read_32(PCM_CON0) & ~(IM_KICK_L | PCM_KICK_L);
	mmio_write_32(PCM_CON0, con0 | SPM_REGWR_CFG_KEY | PCM_CK_EN |
				PCM_KICK_L);
	mmio_write_32(PCM_CON0, con0 | SPM_REGWR_CFG_KEY | PCM_CK_EN);

	return 0;
}

/* Start the PCM on the firmware, in the common scenario */
static int spm_start_pcm(void)
{
	unsigned int i;
	int ret;

	/* Vcore DVFS levels as MediaTek's BL31 sets them before the kick */
	mmio_write_32(SPM_DVS_LEVEL, BIT_32(18) | BIT_32(3));
	mmio_write_32(SPM_DFS_LEVEL, BIT_32(2));
	mmio_write_32(SPM_SW_RSV_9, BIT_32(31) | BIT_32(13));
	mmio_write_32(DVFSRC_EVENT_MASK_CON, U(0x1ffff));
	mmio_write_32(DVFSRC_EVENT_SEL, 0U);

	ret = spm_reset_and_init_pcm();
	if (ret != 0) {
		return ret;
	}

	spm_kick_im_to_fetch();
	spm_init_pcm_register();

	for (i = 0U; i < ARRAY_SIZE(spm_pcm_desc.vec); i++) {
		mmio_write_32(PCM_EVENT_VECTOR(i), spm_pcm_desc.vec[i]);
	}

	spm_set_power_control(&spm_common_ctrl);
	spm_set_wakeup_event(&spm_common_ctrl);

	return spm_kick_pcm_to_run(&spm_common_ctrl);
}

/*
 * Switch the common scenario to new PCM flags, with spm_lock held. The
 * running firmware picks them up on a CPU wake-up event; if the PCM stopped,
 * it is started again on the firmware.
 */
int spm_set_common_pcm_flags(uint32_t pcm_flags)
{
	assert(spm_fw_loaded);

	spm_common_ctrl.pcm_flags = pcm_flags;

	if (mmio_read_32(PCM_REG15_DATA) == 0U) {
		WARN("SPM: PCM stopped, restarting it\n");
		return spm_start_pcm();
	}

	spm_set_power_control(&spm_common_ctrl);
	spm_set_pcm_flags(&spm_common_ctrl);
	spm_send_cpu_wakeup_event();

	return 0;
}

/*
 * Find image "name" in the payload and copy its code to SPM_FW_BASE. The
 * payload is in memory the normal world can change: read every field once.
 */
static int spm_fw_parse(const uint8_t *payload, size_t size,
			const char *name)
{
	char version[SPM_FW_VERSION_LEN];
	char img_name[SPM_FW_NAME_LEN];
	size_t off = 0U;
	size_t img_off;
	size_t code_len;
	size_t ver_len;
	uint32_t magic;
	uint32_t img_size;
	uint16_t words;

	while ((size - off) >= SPM_FW_HDR_LEN) {
		memcpy(&magic, payload + off + SPM_FW_HDR_MAGIC,
		       sizeof(magic));
		memcpy(&img_size, payload + off + SPM_FW_HDR_SIZE,
		       sizeof(img_size));
		memcpy(img_name, payload + off + SPM_FW_HDR_NAME,
		       sizeof(img_name));
		img_name[SPM_FW_NAME_LEN - 1U] = '\0';

		/* The list ends at the first block without the magic */
		if (magic != SPM_FW_MAGIC) {
			break;
		}

		img_off = off + SPM_FW_HDR_LEN;
		if (img_size > (size - img_off)) {
			return MTK_SIP_E_INVALID_PARAM;
		}

		if (strcmp(img_name, name) != 0) {
			off = img_off + img_size;
			continue;
		}

		if (img_size < sizeof(words)) {
			return MTK_SIP_E_INVALID_PARAM;
		}
		memcpy(&words, payload + img_off, sizeof(words));
		code_len = (size_t)words * 4U;
		if ((words == 0U) || (code_len > SPM_FW_SIZE) ||
		    ((sizeof(words) + code_len + SPM_FW_DESC_LEN) >
		     img_size)) {
			return MTK_SIP_E_INVALID_PARAM;
		}

		memcpy((void *)SPM_FW_BASE, payload + img_off + sizeof(words),
		       code_len);
		memcpy(&spm_pcm_desc,
		       payload + img_off + sizeof(words) + code_len,
		       sizeof(spm_pcm_desc));
		if ((spm_pcm_desc.size == 0U) ||
		    (spm_pcm_desc.size > words)) {
			return MTK_SIP_E_INVALID_PARAM;
		}

		ver_len = img_size - sizeof(words) - code_len -
			  SPM_FW_DESC_LEN;
		if (ver_len > (sizeof(version) - 1U)) {
			ver_len = sizeof(version) - 1U;
		}
		memcpy(version, payload + img_off + sizeof(words) + code_len +
				SPM_FW_DESC_LEN, ver_len);
		version[ver_len] = '\0';
		NOTICE("SPM: firmware %s, version %s\n", name, version);

		return MTK_SIP_E_SUCCESS;
	}

	return MTK_SIP_E_NOT_SUPPORTED;
}

/*
 * SPM_ARGS(SPMFW_INIT): take the "spmfw" payload from BL33. Accepted once,
 * before spm_fw_lock() is called; a zero address and size only close the
 * window.
 */
int spm_fw_load(uintptr_t addr, size_t size)
{
	uintptr_t map_base;
	size_t map_size;
	int ret;

	spin_lock(&spm_fw_load_lock);

	if (!spm_fw_window_open) {
		spin_unlock(&spm_fw_load_lock);
		return MTK_SIP_E_PERMISSION_DENY;
	}
	spm_fw_window_open = false;

	if ((addr == 0U) && (size == 0U)) {
		INFO("SPM: BL33 has no firmware\n");
		ret = MTK_SIP_E_SUCCESS;
		goto out;
	}

	/* A non-secure buffer in DRAM, below 4 GiB */
	if ((size == 0U) || (size > SPM_PAYLOAD_MAX_SIZE) ||
	    ((addr % 4U) != 0U) || (addr < DRAM_BASE) ||
	    ((addr + size) > PLAT_PHY_ADDR_SPACE_SIZE) ||
	    (((addr + size) > TZRAM_BASE) &&
	     (addr < (TZRAM_BASE + TZRAM_SIZE)))) {
		ret = MTK_SIP_E_INVALID_PARAM;
		goto out;
	}

	if (spm_fw_idx < 0) {
		ret = MTK_SIP_E_NOT_SUPPORTED;
		goto out;
	}

	map_base = round_down(addr, PAGE_SIZE);
	map_size = round_up(addr + size, PAGE_SIZE) - map_base;
	if (mmap_add_dynamic_region(map_base, map_base, map_size,
				    MT_MEMORY | MT_RO | MT_NS) != 0) {
		ret = MTK_SIP_E_INVALID_PARAM;
		goto out;
	}

	ret = spm_fw_parse((const uint8_t *)addr, size,
			   spm_fw_images[spm_fw_idx].name);

	(void)mmap_remove_dynamic_region(map_base, map_size);

	if (ret != MTK_SIP_E_SUCCESS) {
		ERROR("SPM: bad or no firmware for this DRAM (%d)\n", ret);
		goto out;
	}

	/* The SPM fetches the code from DRAM */
	dsbsy();

	spm_lock_get();
	if (spm_start_pcm() == 0) {
		spm_fw_loaded = true;
	} else {
		ret = MTK_SIP_E_INVALID_PARAM;
	}
	spm_lock_release();

out:
	spin_unlock(&spm_fw_load_lock);
	return ret;
}

/* Stop accepting the firmware: the OS may be running */
void spm_fw_lock(void)
{
	spin_lock(&spm_fw_load_lock);
	spm_fw_window_open = false;
	spin_unlock(&spm_fw_load_lock);
}

void spm_boot_init(void)
{
	unsigned int i;

	/* Enable register writes */
	mmio_write_32(POWERON_CONFIG_EN, SPM_REGWR_CFG_KEY | BCLK_CG_EN |
					 MD_BCLK_CG_EN);

	mmio_write_32(SPM_POWER_ON_VAL1, POWER_ON_VAL1_DEF);
	mmio_write_32(PCM_PWR_IO_EN, 0U);

	/* Reset the PCM */
	mmio_write_32(PCM_CON0, SPM_REGWR_CFG_KEY | PCM_CK_EN | PCM_SW_RESET);
	mmio_write_32(PCM_CON0, SPM_REGWR_CFG_KEY | PCM_CK_EN);
	if ((mmio_read_32(PCM_FSM_STA) & PCM_FSM_STA_MASK) !=
	    PCM_FSM_STA_DEF) {
		ERROR("SPM: PCM reset failed (0x%x)\n",
		      mmio_read_32(PCM_FSM_STA));
	}

	mmio_write_32(PCM_CON0, SPM_REGWR_CFG_KEY | PCM_CK_EN |
				EN_IM_SLEEP_DVS);
	mmio_write_32(PCM_CON1, SPM_REGWR_CFG_KEY | EVENT_LOCK_EN |
				SPM_SRAM_ISOINT_B | MIF_APBEN |
				SCP_APB_INTERNAL_EN);
	mmio_write_32(PCM_IM_PTR, 0U);
	mmio_write_32(PCM_IM_LEN, 0U);

	mmio_setbits_32(SPM_CLK_CON, SPM_CLK_CON_INIT);

	/* Clean the wake-up events and the interrupt status */
	mmio_write_32(SPM_WAKEUP_EVENT_MASK, SPM_WAKEUP_EVENT_MASK_DEF);
	mmio_write_32(SPM_IRQ_MASK, ISRM_ALL);
	mmio_write_32(SPM_IRQ_STA, ISRC_ALL);
	mmio_write_32(SPM_SWINT_CLR, PCM_SW_INT_ALL);

	/* r7 from SPM_POWER_ON_VAL1 */
	mmio_write_32(PCM_REG_DATA_INI, mmio_read_32(SPM_POWER_ON_VAL1));
	mmio_write_32(PCM_PWR_IO_EN, PCM_RF_SYNC_R7);
	mmio_write_32(PCM_PWR_IO_EN, 0U);

	mmio_write_32(DDR_EN_DBC_LEN, U(0x154) | (U(0x154) << 10) |
				      (U(0x154) << 20));
	mmio_clrsetbits_32(SPARE_ACK_MASK, SPARE_ACK_MASK_B_BIT1,
			   SPARE_ACK_MASK_B_BIT0);
	mmio_write_32(SPM_PC_TRACE_CON, SPM_PC_TRACE_OFFSET |
					SPM_PC_TRACE_HW_EN);

	/* PMIC wrapper commands of the PCM */
	for (i = 0U; i < ARRAY_SIZE(spm_pmic_wrap_cmds); i++) {
		mmio_write_32(SPM_DVFS_CMD(i),
			      ((uint32_t)spm_pmic_wrap_cmds[i].addr << 16) |
			      spm_pmic_wrap_cmds[i].wdata);
	}
}
