/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef SPM_H
#define SPM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* SPM_FIRMWARE_STATUS SiP call results, as MediaTek's BL31 returns them */
#define SPM_FW_STATUS_NOT_LOADED	U(0)
#define SPM_FW_STATUS_LOADED		U(1)
#define SPM_FW_STATUS_RUNNING		U(2)

/* DRAM types of the preloader's EMI_INFO boot tag */
#define SPM_DRAM_TYPE_LPDDR3		U(3)
#define SPM_DRAM_TYPE_LPDDR4		U(5)
#define SPM_DRAM_TYPE_LPDDR4X		U(6)

/*
 * Settings of one SPM scenario. The register values follow MediaTek's
 * "struct pwr_ctrl" field by field; only the fields that the vendor Linux
 * kernel changes at run time are kept apart.
 */
struct pwr_ctrl {
	uint32_t pcm_flags;
	uint32_t pcm_flags1;
	uint32_t timer_val;		/* 32 kHz ticks, 0: no timer wake-up */
	uint32_t wake_src;
	bool wdt_disable;

	uint32_t ap_standby_con;
	uint32_t src_req;
	uint32_t src_mask;
	uint32_t src2_mask;
	uint32_t src3_mask;
	uint32_t wakeup_event_mask;
	uint32_t wakeup_event_ext_mask;
	uint8_t wfi_en;			/* one bit per CPU */
};

struct wake_status {
	uint32_t assert_pc;
	uint32_t r12;
	uint32_t r12_ext;
	uint32_t raw_sta;
	uint32_t raw_ext_sta;
	uint32_t wake_misc;
	uint32_t timer_out;
	uint32_t r13;
	uint32_t idle_sta;
	uint32_t req_sta;
	uint32_t debug_flag;
	uint32_t debug_flag1;
	uint32_t event_reg;
	uint32_t isr;
};

void spm_boot_init(void);
void spm_set_dram_info(uint32_t dram_type, uint32_t data_rate);
int spm_fw_load(uintptr_t addr, size_t size);
void spm_fw_lock(void);
uint32_t spm_fw_status(void);
int spm_fw_index(void);
uint32_t spm_dram_type(void);

uint32_t spm_common_pcm_flags(void);
int spm_set_common_pcm_flags(uint32_t pcm_flags);
void spm_set_vcore_cmd(unsigned int cmd, uint32_t uv);

void spm_lock_get(void);
void spm_lock_release(void);

void spm_set_cpu_status(unsigned int cpu);
void spm_set_power_control(const struct pwr_ctrl *pwrctrl);
void spm_set_wakeup_event(const struct pwr_ctrl *pwrctrl);
void spm_set_pcm_flags(const struct pwr_ctrl *pwrctrl);
void spm_src_req_update(const struct pwr_ctrl *pwrctrl,
			uint32_t resource_usage);
void spm_set_pcm_wdt(bool enable);
void spm_send_cpu_wakeup_event(void);
void spm_get_wakeup_status(struct wake_status *wakesta);
void spm_clean_after_wakeup(void);
void spm_output_wake_reason(const struct wake_status *wakesta,
			    const char *scenario);

void spm_irq0_handler(uint32_t isr);
void spm_ap_mdsrc_req(bool enable);

#endif /* SPM_H */
