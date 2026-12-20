/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * System suspend through the SPM firmware.
 *
 * The PCM firmware is already running (see spm.c): BL31 programs the suspend
 * scenario, then sends the PCM a CPU wake-up event. The firmware powers down
 * the CPUs, MCUSYS and the infra once every CPU is in WFI, and powers them up
 * again on one of the wake-up sources; the CPU then resumes at the BL31 warm
 * entry point.
 *
 * The scenario settings are those of MediaTek's BL31 for MT6765
 * (mt_spm_sleep.c). The vendor Linux SPM driver may change a few of them
 * through SiP calls before it suspends.
 *
 * These functions run on the last CPU on, with its data cache off: they take
 * no lock.
 */

#include <common/debug.h>
#include <drivers/arm/gicv3.h>
#include <lib/mmio.h>
#include <plat/common/platform.h>

#include <mtk_sip_svc.h>
#include <platform_def.h>
#include <rgu.h>
#include <spm.h>
#include <spm_reg.h>
#include <spm_suspend.h>
#include <sspm.h>

#define WAKE_SRC_FOR_SUSPEND						\
	(WAKE_SRC_R12_PCM_TIMER | WAKE_SRC_R12_SSPM_WDT_EVENT_B |	\
	 WAKE_SRC_R12_KP_IRQ_B | WAKE_SRC_R12_APWDT_EVENT_B |		\
	 WAKE_SRC_R12_CONN2AP_SPM_WAKEUP_B | WAKE_SRC_R12_EINT_EVENT_B |	\
	 WAKE_SRC_R12_CONN_WDT_IRQ_B | WAKE_SRC_R12_CCIF0_EVENT_B |	\
	 WAKE_SRC_R12_SSPM_SPM_IRQ_B | WAKE_SRC_R12_SCP_SPM_IRQ_B |	\
	 WAKE_SRC_R12_SCP_WDT_EVENT_B | WAKE_SRC_R12_USB_CDSC_B |	\
	 WAKE_SRC_R12_USB_POWERDWN_B | WAKE_SRC_R12_SYS_TIMER_EVENT_B |	\
	 WAKE_SRC_R12_EINT_EVENT_SECURE_B | WAKE_SRC_R12_CCIF1_EVENT_B |	\
	 WAKE_SRC_R12_MD2AP_PEER_EVENT_B | WAKE_SRC_R12_MD1_WDT_B |	\
	 WAKE_SRC_R12_CLDMA_EVENT_B | WAKE_SRC_R12_SEJ_WDT_GPT_B)

/*
 * SPM_AP_STANDBY_CON: all CPUs in WFI; modem DDR_EN debounce; modem, SSPM,
 * SCP, SRCCLKENI and CONNSYS requests honoured; CONNSYS SRCCLKENA select.
 */
#define SUSPEND_AP_STANDBY_CON						\
	(BIT_32(0) | BIT_32(18) | (U(1) << 20) | BIT_32(22) | BIT_32(23) |	\
	 BIT_32(24) | BIT_32(27) | BIT_32(28) | (U(1) << 30))

/*
 * SPM_SRC_MASK: CSYSPWRREQ, CCIF0-3 events, modem SRCCLKENA0 and APSRC
 * requests to the infra, CONNSYS APSRC and infra requests.
 */
#define SUSPEND_SRC_MASK						\
	(BIT_32(0) | (U(0xff) << 1) | BIT_32(9) | BIT_32(14) | BIT_32(15) |	\
	 BIT_32(16) | BIT_32(22))

/* SPM_SRC2_MASK and SPM_SRC3_MASK: modem, CONNSYS, SSPM and SCP DDR_EN */
#define SUSPEND_SRC2_MASK	(BIT_32(0) | BIT_32(2) | BIT_32(3) | BIT_32(4))
#define SUSPEND_SRC3_MASK	(BIT_32(0) | BIT_32(2) | BIT_32(3) | BIT_32(4))

/* Until the OS changes them: the vendor kernel's defaults */
static struct pwr_ctrl spm_suspend_ctrl = {
	.pcm_flags = SPM_FLAG_DIS_VCORE_DVS | SPM_FLAG_DIS_VCORE_DFS |
		     SPM_FLAG_DIS_ATF_ABORT | SPM_FLAG_SUSPEND_OPTION,
	.wake_src = WAKE_SRC_FOR_SUSPEND,
	.ap_standby_con = SUSPEND_AP_STANDBY_CON,
	.src_mask = SUSPEND_SRC_MASK,
	.src2_mask = SUSPEND_SRC2_MASK,
	.src3_mask = SUSPEND_SRC3_MASK,
	.wakeup_event_mask = U(0xf1782210),
	.wakeup_event_ext_mask = U(0xffffffff),
	.wfi_en = U(0xff),
};

/* Resources the OS asks to keep on in suspend (SUSPEND_ARGS) */
static uint32_t spm_suspend_resource_usage;

/*
 * Whether the OS sends the SSPM its suspend commands itself. The vendor
 * kernel does, then calls SUSPEND_ARGS, before every suspend; for any other
 * OS BL31 sends them.
 */
static bool spm_suspend_os_tells_sspm;

/* SYSCLK settle time, in 32 kHz cycles, for the modem power down */
#define SPM_SYSCLK_SETTLE	U(99)

/*
 * Edge triggered interrupts that the OS registers, by index, and the wake-up
 * source that stands for them: when that source woke the system, the
 * interrupt is set pending again on resume, as the GIC lost it.
 */
#define SPM_EDGE_IRQ_NUM	U(4)

static const uint32_t spm_edge_irq_wake_src[SPM_EDGE_IRQ_NUM] = {
	0U,					/* infracfg */
	WAKE_SRC_R12_KP_IRQ_B,			/* keypad */
	WAKE_SRC_R12_MD1_WDT_B,			/* modem */
	WAKE_SRC_R12_SYS_CIRQ_IRQ_B,		/* display RDMA0 */
};

static uint32_t spm_edge_irqs[SPM_EDGE_IRQ_NUM];

/* Indices of the vendor kernel's struct pwr_ctrl fields (PW_*) */
#define PW_PCM_FLAGS		U(0)
#define PW_PCM_FLAGS1		U(4)
#define PW_TIMER_VAL		U(8)
#define PW_WAKE_SRC		U(12)
#define PW_WDT_DISABLE		U(15)
#define PW_SPM_APSRC_REQ	U(33)
#define PW_SPM_F26M_REQ		U(34)
#define PW_SPM_INFRA_REQ	U(35)
#define PW_SPM_VRF18_REQ	U(36)
#define PW_SPM_DDREN_REQ	U(37)

#define SPM_PWR_CTRL_SUSPEND	U(0)

void spm_suspend_args(uint32_t pcm_flags, uint32_t pcm_flags1,
		      uint32_t timer_val, uint32_t resource_usage)
{
	spm_lock_get();
	spm_suspend_ctrl.pcm_flags = pcm_flags;
	spm_suspend_ctrl.pcm_flags1 = pcm_flags1;
	spm_suspend_ctrl.timer_val = timer_val;
	spm_suspend_resource_usage = resource_usage;
	spm_suspend_os_tells_sspm = true;
	spm_lock_release();
}

static uint32_t spm_src_req_bit(unsigned int index)
{
	switch (index) {
	case PW_SPM_APSRC_REQ:
		return SPM_APSRC_REQ;
	case PW_SPM_F26M_REQ:
		return SPM_F26M_REQ;
	case PW_SPM_INFRA_REQ:
		return SPM_INFRA_REQ;
	case PW_SPM_VRF18_REQ:
		return SPM_VRF18_REQ;
	case PW_SPM_DDREN_REQ:
		return SPM_DDREN_REQ;
	default:
		return 0U;
	}
}

/*
 * PWR_CTRL_ARGS: change a suspend setting. Only the fields the vendor kernel
 * sets outside of its debug interface are supported.
 */
int spm_pwr_ctrl_set(unsigned int id, unsigned int index, uint32_t val)
{
	struct pwr_ctrl *ctrl = &spm_suspend_ctrl;
	uint32_t bit = spm_src_req_bit(index);
	int ret = MTK_SIP_E_SUCCESS;

	if (id != SPM_PWR_CTRL_SUSPEND) {
		return MTK_SIP_E_NOT_SUPPORTED;
	}

	spm_lock_get();

	if (bit != 0U) {
		if (val != 0U) {
			ctrl->src_req |= bit;
		} else {
			ctrl->src_req &= ~bit;
		}
	} else if (index == PW_PCM_FLAGS) {
		ctrl->pcm_flags = val;
	} else if (index == PW_PCM_FLAGS1) {
		ctrl->pcm_flags1 = val;
	} else if (index == PW_TIMER_VAL) {
		ctrl->timer_val = val;
	} else if (index == PW_WAKE_SRC) {
		ctrl->wake_src = val;
	} else if (index == PW_WDT_DISABLE) {
		ctrl->wdt_disable = (val != 0U);
	} else {
		ret = MTK_SIP_E_NOT_SUPPORTED;
	}

	spm_lock_release();

	return ret;
}

/* GET_PWR_CTRL_ARGS: read a suspend setting, 0 if not supported */
uint32_t spm_pwr_ctrl_get(unsigned int id, unsigned int index)
{
	const struct pwr_ctrl *ctrl = &spm_suspend_ctrl;
	uint32_t bit = spm_src_req_bit(index);

	if (id != SPM_PWR_CTRL_SUSPEND) {
		return 0U;
	}

	if (bit != 0U) {
		return ((ctrl->src_req & bit) != 0U) ? 1U : 0U;
	}

	switch (index) {
	case PW_PCM_FLAGS:
		return ctrl->pcm_flags;
	case PW_PCM_FLAGS1:
		return ctrl->pcm_flags1;
	case PW_TIMER_VAL:
		return ctrl->timer_val;
	case PW_WAKE_SRC:
		return ctrl->wake_src;
	case PW_WDT_DISABLE:
		return ctrl->wdt_disable ? 1U : 0U;
	default:
		return 0U;
	}
}

/*
 * SPM_ARGS(PCM_WDT): arm the PCM watchdog around suspend, the TOPRGU one
 * being stopped meanwhile, unless the OS disabled it (PW_WDT_DISABLE).
 */
void spm_suspend_pcm_wdt(bool enable, uint32_t time)
{
	spm_lock_get();

	if (time != 0U) {
		mmio_write_32(PCM_TIMER_VAL, time);
	}

	if (!spm_suspend_ctrl.wdt_disable) {
		if (enable) {
			spm_set_pcm_wdt(true);
			rgu_suspend_notify();
		} else {
			rgu_resume_notify();
			spm_set_pcm_wdt(false);
		}
	}

	spm_lock_release();
}

int spm_suspend_reg_irq(uint32_t irq, uint32_t index)
{
	/* Shared peripheral interrupts only */
	if ((index >= SPM_EDGE_IRQ_NUM) || (irq < MIN_SPI_ID) ||
	    (irq > MAX_SPI_ID)) {
		return MTK_SIP_E_INVALID_PARAM;
	}

	spm_edge_irqs[index] = irq;

	return MTK_SIP_E_SUCCESS;
}

/* Replay the edge triggered interrupts that woke the system */
void spm_suspend_set_pending_irqs(void)
{
	uint32_t wake = mmio_read_32(SPM_SW_RSV_0);
	unsigned int i;

	for (i = 0U; i < SPM_EDGE_IRQ_NUM; i++) {
		if ((spm_edge_irqs[i] != 0U) &&
		    ((wake & spm_edge_irq_wake_src[i]) != 0U)) {
			gicv3_set_interrupt_pending(spm_edge_irqs[i],
						    plat_my_core_pos());
		}
	}
}

/* Program the suspend scenario: the PCM takes over once this CPU is in WFI */
void spm_suspend(void)
{
	struct pwr_ctrl *ctrl = &spm_suspend_ctrl;
	const uint32_t dvfs_flags = SPM_FLAG_DIS_VCORE_DVS |
				    SPM_FLAG_DIS_VCORE_DFS;

	/*
	 * Vcore DVFS as in the common scenario, which the firmware returns to
	 * on resume: disabled until the OS DVFSRC driver starts it. MC-DSR is
	 * never used.
	 */
	ctrl->pcm_flags = (ctrl->pcm_flags & ~dvfs_flags) |
			  (spm_common_pcm_flags() & dvfs_flags);
	ctrl->pcm_flags1 |= SPM_FLAG1_DISABLE_MCDSR;

	/* An SSPM that does not answer cannot stop the suspend */
	if (!spm_suspend_os_tells_sspm) {
		(void)sspm_spm_command(SSPM_SPM_SUSPEND);
	}

	spm_set_cpu_status(plat_my_core_pos());
	mmio_write_32(SPM_CLK_SETTLE, SPM_SYSCLK_SETTLE);
	spm_set_power_control(ctrl);
	spm_set_wakeup_event(ctrl);
	spm_set_pcm_flags(ctrl);
	spm_src_req_update(ctrl, spm_suspend_resource_usage);

	/*
	 * The PCM watchdog guards the sleep in place of the TOPRGU one, as
	 * the vendor kernel asks for with SPM_ARGS(PCM_WDT): the TOPRGU
	 * watchdog keeps counting while the system sleeps, and would wake it
	 * up with its interrupt and then reset it.
	 */
	if (!ctrl->wdt_disable) {
		spm_set_pcm_wdt(true);
		rgu_suspend_notify();
	}

	/* Restart the record of the 26 MHz clock off time */
	mmio_write_32(SPM_PASR_DPD_0, 0U);
	mmio_write_32(SPM_PASR_DPD_1, 0U);

	spm_send_cpu_wakeup_event();
}

/* Back from suspend, or from an aborted suspend */
void spm_suspend_finish(void)
{
	struct wake_status wakesta;

	spm_get_wakeup_status(&wakesta);
	spm_clean_after_wakeup();

	/*
	 * Give the TOPRGU watchdog back and stop the PCM one, which an OS
	 * using SYSTEM_SUSPEND would not do. The vendor kernel asks for it
	 * again with SPM_ARGS(PCM_WDT), which then changes nothing.
	 */
	rgu_resume_notify();
	spm_set_pcm_wdt(false);

	if (spm_suspend_os_tells_sspm) {
		spm_suspend_os_tells_sspm = false;
	} else {
		(void)sspm_spm_command(SSPM_SPM_RESUME);
	}

	spm_output_wake_reason(&wakesta, "suspend");
}
