/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * Vcore DVFS.
 *
 * The DVFSRC (DVFS resource collector) picks one of 16 levels, each a Vcore
 * level (0 - 3) and a DRAM level (0 - 2), from the requests of software, of
 * the bus masters' bandwidth and of the modem. The SPM firmware carries the
 * chosen level out: it sets Vcore through its PMIC wrapper commands and moves
 * the DRAM controller between its frequency settings.
 *
 * BL31 sets this up when the Linux DVFSRC driver (mtk-dvfsrc) makes the
 * VCOREFS_CONTROL SiP call, with the settings of MediaTek's BL31 for MT6765:
 * - INIT sets the Vcore of each level from the eFuses, enables Vcore DVFS in
 *   the common scenario of the SPM firmware and programs the DVFSRC level
 *   table and thresholds, while holding the DVFSRC at its top level;
 * - START releases the hold. From then on the OS drives the DVFSRC through
 *   its software request and bandwidth registers.
 */

#include <stdbool.h>

#include <common/debug.h>
#include <lib/mmio.h>
#include <lib/utils_def.h>

#include <mtk_sip_svc.h>
#include <platform_def.h>
#include <rgu.h>
#include <spm.h>
#include <spm_reg.h>
#include <spm_vcorefs.h>

/* DVFSRC registers */
#define DVFSRC_BASIC_CONTROL		(DVFSRC_BASE + U(0x000))
#define DVFSRC_EMI_REQUEST		(DVFSRC_BASE + U(0x00c))
#define DVFSRC_EMI_REQUEST3		(DVFSRC_BASE + U(0x014))
#define DVFSRC_EMI_HRT			(DVFSRC_BASE + U(0x018))
#define DVFSRC_EMI_QOS0			(DVFSRC_BASE + U(0x024))
#define DVFSRC_EMI_QOS1			(DVFSRC_BASE + U(0x028))
#define DVFSRC_EMI_MD2SPM0		(DVFSRC_BASE + U(0x030))
#define DVFSRC_EMI_MD2SPM1		(DVFSRC_BASE + U(0x034))
#define DVFSRC_EMI_MD2SPM2		(DVFSRC_BASE + U(0x038))
#define DVFSRC_EMI_MD2SPM0_T		(DVFSRC_BASE + U(0x03c))
#define DVFSRC_EMI_MD2SPM1_T		(DVFSRC_BASE + U(0x040))
#define DVFSRC_EMI_MD2SPM2_T		(DVFSRC_BASE + U(0x044))
#define DVFSRC_VCORE_HRT		(DVFSRC_BASE + U(0x050))
#define DVFSRC_MD_SW_CONTROL		(DVFSRC_BASE + U(0x084))
#define DVFSRC_INT_EN			(DVFSRC_BASE + U(0x09c))
#define DVFSRC_TIMEOUT_NEXTREQ		(DVFSRC_BASE + U(0x0d8))
#define DVFSRC_LEVEL_LABEL(n)		(DVFSRC_BASE + U(0x0e0) + ((n) * 4U))
#define DVFSRC_SW_BW_4			(DVFSRC_BASE + U(0x170))
#define DVFSRC_QOS_EN			(DVFSRC_BASE + U(0x180))
#define DVFSRC_FORCE			(DVFSRC_BASE + U(0x300))
#define DVFSRC_RSRV_1			(DVFSRC_BASE + U(0x604))

/* Bandwidth request of SW_BW_4 that holds the DVFSRC at its top level */
#define DVFSRC_BW_HOLD			U(0xff)

/* DVFSRC clock gate: MODULE_SW_CG_1, 1 when gated */
#define INFRA_MODULE_SW_CG_1_STA	(INFRACFG_AO_BASE + U(0x94))
#define INFRA_CG_DVFSRC			BIT_32(7)

/* eFuses of the Vcore voltage binning */
#define EFUSE_PTPOD0			(EFUSEC_BASE + U(0x580))
#define EFUSE_PTPOD10			(EFUSEC_BASE + U(0x5a8))
#define EFUSE_FAB_INFO2			(EFUSEC_BASE + U(0x7a8))

/* PTPOD0 of a part without binning data */
#define EFUSE_PTPOD0_BLANK		U(0x0000ff00)

/* PTPOD10: Vcore level 1 margin, in 25 mV steps (3 means 2) */
#define PTPOD10_L1_BIN_SHIFT		U(10)
#define PTPOD10_L1_BIN_MASK		U(0x3)
/* PTPOD10: Vcore level 0 needs a 25 mV raise when this field is 0 */
#define PTPOD10_L0_BIN_SHIFT		U(4)
#define PTPOD10_L0_BIN_MASK		U(0x3f)
/* FAB_INFO2: levels 0 and 1 must run at the level 2 voltage */
#define FAB_INFO2_NO_LOW_VCORE		BIT_32(0)

#define VCORE_BIN_STEP_UV		U(25000)
#define VCORE_AGING_MARGIN_UV		U(12500)

#define VCORE_LEVELS			U(4)
#define DVFSRC_LEVELS			U(16)

/*
 * PMIC wrapper command of the SPM firmware that sets each Vcore level.
 * Command 1 is left at its boot value, no DVFSRC level uses it.
 */
static const unsigned int vcore_level_cmd[VCORE_LEVELS] = { 4U, 3U, 2U, 0U };

/*
 * DVFSRC level table: the Vcore level, DRAM level and a sub-level telling
 * apart levels of the same Vcore and DRAM, two levels per register, the even
 * one in the low half. The OS level table must match it.
 */
#define DVFSRC_LABEL(vcore, dram, sub)	\
	((uint16_t)((vcore) | ((dram) << 4) | ((sub) << 8)))

static const uint16_t dvfsrc_level_labels[DVFSRC_LEVELS] = {
	DVFSRC_LABEL(0, 0, 0), DVFSRC_LABEL(1, 0, 0),
	DVFSRC_LABEL(1, 0, 1), DVFSRC_LABEL(2, 0, 0),
	DVFSRC_LABEL(2, 1, 0), DVFSRC_LABEL(2, 0, 1),
	DVFSRC_LABEL(2, 1, 1), DVFSRC_LABEL(2, 1, 2),
	DVFSRC_LABEL(3, 1, 0), DVFSRC_LABEL(3, 2, 0),
	DVFSRC_LABEL(3, 1, 1), DVFSRC_LABEL(3, 2, 1),
	DVFSRC_LABEL(3, 1, 2), DVFSRC_LABEL(3, 2, 2),
	DVFSRC_LABEL(3, 2, 3), DVFSRC_LABEL(3, 2, 3),
};

struct dvfsrc_reg_val {
	uintptr_t reg;
	uint32_t val;
};

/* EMI and Vcore real-time bandwidth thresholds, by DRAM type */
static const struct dvfsrc_reg_val dvfsrc_thresholds_lpddr4[] = {
	{ DVFSRC_EMI_HRT, U(0x003e362c) },
	{ DVFSRC_EMI_QOS0, U(0x33) },
	{ DVFSRC_EMI_QOS1, U(0x4c) },
	{ DVFSRC_VCORE_HRT, U(0x36) },
};

static const struct dvfsrc_reg_val dvfsrc_thresholds_lpddr3[] = {
	{ DVFSRC_EMI_HRT, U(0x20) },
	{ DVFSRC_EMI_QOS0, U(0x26) },
	{ DVFSRC_EMI_QOS1, U(0x33) },
	{ DVFSRC_VCORE_HRT, U(0x20) },
};

/* Requests the DVFSRC follows: EMI bandwidth, modem, timeouts, interrupts */
static const struct dvfsrc_reg_val dvfsrc_requests[] = {
	{ DVFSRC_EMI_REQUEST, U(0x00240009) },
	{ DVFSRC_EMI_REQUEST3, U(0x09000000) },
	{ DVFSRC_EMI_MD2SPM0, U(0x3f) },
	{ DVFSRC_EMI_MD2SPM1, U(0) },
	{ DVFSRC_EMI_MD2SPM2, U(0x80c0) },
	{ DVFSRC_EMI_MD2SPM0_T, U(0x7) },
	{ DVFSRC_EMI_MD2SPM1_T, U(0x38) },
	{ DVFSRC_EMI_MD2SPM2_T, U(0x80c0) },
	{ DVFSRC_MD_SW_CONTROL, U(0x20000000) },
	{ DVFSRC_TIMEOUT_NEXTREQ, U(0x14) },
	{ DVFSRC_INT_EN, U(0x3) },
};

/* Enable the DVFSRC, forced to its top level, then let it run */
static const struct dvfsrc_reg_val dvfsrc_enable[] = {
	{ DVFSRC_FORCE, U(0x40000000) },
	{ DVFSRC_RSRV_1, U(0xc) },
	{ DVFSRC_QOS_EN, U(0x0001027b) },
	{ DVFSRC_BASIC_CONTROL, U(0x0000407b) },
	{ DVFSRC_FORCE, U(0) },
	{ DVFSRC_BASIC_CONTROL, U(0x0000017b) },
};

static bool dvfsrc_ready;
static bool vcorefs_dvfs_enabled;

static void dvfsrc_write_regs(const struct dvfsrc_reg_val *regs,
			      unsigned int count)
{
	unsigned int i;

	for (i = 0U; i < count; i++) {
		mmio_write_32(regs[i].reg, regs[i].val);
	}
}

static void dvfsrc_init(void)
{
	unsigned int i;

	if (spm_dram_type() == SPM_DRAM_TYPE_LPDDR3) {
		dvfsrc_write_regs(dvfsrc_thresholds_lpddr3,
				  ARRAY_SIZE(dvfsrc_thresholds_lpddr3));
	} else {
		dvfsrc_write_regs(dvfsrc_thresholds_lpddr4,
				  ARRAY_SIZE(dvfsrc_thresholds_lpddr4));
	}

	dvfsrc_write_regs(dvfsrc_requests, ARRAY_SIZE(dvfsrc_requests));

	for (i = 0U; i < (DVFSRC_LEVELS / 2U); i++) {
		mmio_write_32(DVFSRC_LEVEL_LABEL(i),
			      dvfsrc_level_labels[2U * i] |
			      ((uint32_t)dvfsrc_level_labels[(2U * i) + 1U] <<
			       16));
	}

	dvfsrc_write_regs(dvfsrc_enable, ARRAY_SIZE(dvfsrc_enable));

	rgu_enable_dvfsrc();
}

static bool vcore_bin_blank(uint32_t ptpod0)
{
	return (ptpod0 == 0U) || (ptpod0 == EFUSE_PTPOD0_BLANK);
}

/*
 * Vcore of each level: 0.65 V, 0.7 V less the modem margin, 0.7 V and
 * 0.8 V, raised or lowered as the eFuses and the Vcore mode say.
 */
static void vcorefs_set_vcore(uint32_t vmode)
{
	uint32_t ptpod0 = mmio_read_32(EFUSE_PTPOD0);
	uint32_t ptpod10 = mmio_read_32(EFUSE_PTPOD10);
	uint32_t uv[VCORE_LEVELS];
	uint32_t bin;
	unsigned int i;

	uv[3] = 800000U;
	uv[2] = 700000U;

	bin = (ptpod10 >> PTPOD10_L1_BIN_SHIFT) & PTPOD10_L1_BIN_MASK;
	uv[1] = 700000U - (MIN(bin, 2U) * VCORE_BIN_STEP_UV);

	uv[0] = 650000U;
	if (!vcore_bin_blank(ptpod0) &&
	    (((ptpod10 >> PTPOD10_L0_BIN_SHIFT) & PTPOD10_L0_BIN_MASK) == 0U)) {
		uv[0] += VCORE_BIN_STEP_UV;
	}
	uv[1] = MAX(uv[1], uv[0]);

	switch (vmode) {
	case VCOREFS_VMODE_HV:
		uv[3] = 843750U;
		uv[2] = 737500U;
		uv[1] = 737500U;
		uv[0] = (uv[0] == 675000U) ? 712500U : 687500U;
		break;
	case VCOREFS_VMODE_LV:
		uv[3] = 756250U;
		uv[2] = 662500U;
		uv[1] = 662500U;
		uv[0] = (uv[0] == 675000U) ? 637500U : 612500U;
		break;
	case VCOREFS_VMODE_AGING:
		for (i = 0U; i < VCORE_LEVELS; i++) {
			uv[i] -= VCORE_AGING_MARGIN_UV;
		}
		break;
	default:
		break;
	}

	if ((mmio_read_32(EFUSE_FAB_INFO2) & FAB_INFO2_NO_LOW_VCORE) != 0U) {
		uv[1] = uv[2];
		uv[0] = uv[2];
	}

	for (i = 0U; i < VCORE_LEVELS; i++) {
		spm_set_vcore_cmd(vcore_level_cmd[i], uv[i]);
	}

	INFO("SPM: Vcore levels %u %u %u %u uV\n", uv[0], uv[1], uv[2], uv[3]);
}

/*
 * VCOREFS_CONTROL INIT: "flags" can keep Vcore or DRAM scaling disabled, and
 * "vmode" picks the Vcore mode. Returns the index of the SPM firmware, which
 * tells the OS the DRAM type, in "fw_idx". Can be repeated, e.g. when the OS
 * driver probes again; the DVFSRC itself is only programmed once.
 */
int spm_vcorefs_init(uint32_t flags, uint32_t vmode, uint32_t *fw_idx)
{
	uint32_t pcm_flags = SPM_FLAG_RUN_COMMON_SCENARIO;
	int ret;

	if (spm_fw_status() == SPM_FW_STATUS_NOT_LOADED) {
		return MTK_SIP_E_NOT_SUPPORTED;
	}

	if (vmode > VCOREFS_VMODE_AGING) {
		return MTK_SIP_E_INVALID_PARAM;
	}

	/* An access to the DVFSRC with its clock gated would hang */
	if ((mmio_read_32(INFRA_MODULE_SW_CG_1_STA) & INFRA_CG_DVFSRC) != 0U) {
		ERROR("SPM: DVFSRC clock is gated\n");
		return MTK_SIP_E_NOT_SUPPORTED;
	}

	spm_lock_get();

	vcorefs_set_vcore(vmode);

	/* As with MediaTek's BL31, parts without binning data keep DVFS off */
	if (vcore_bin_blank(mmio_read_32(EFUSE_PTPOD0))) {
		WARN("SPM: no Vcore binning data, DVFS disabled\n");
		flags |= VCOREFS_FLAG_DIS_DVS | VCOREFS_FLAG_DIS_DFS;
	}

	if ((flags & VCOREFS_FLAG_DIS_DVS) != 0U) {
		pcm_flags |= SPM_FLAG_DIS_VCORE_DVS;
	}
	if ((flags & VCOREFS_FLAG_DIS_DFS) != 0U) {
		pcm_flags |= SPM_FLAG_DIS_VCORE_DFS;
	}
	vcorefs_dvfs_enabled = ((flags & (VCOREFS_FLAG_DIS_DVS |
					  VCOREFS_FLAG_DIS_DFS)) == 0U);

	ret = spm_set_common_pcm_flags(pcm_flags);
	if (ret != 0) {
		spm_lock_release();
		return MTK_SIP_E_INVALID_PARAM;
	}

	mmio_write_32(DVFSRC_SW_BW_4, DVFSRC_BW_HOLD);

	if (!dvfsrc_ready) {
		dvfsrc_init();
		dvfsrc_ready = true;
	}

	spm_lock_release();

	*fw_idx = (uint32_t)spm_fw_index();

	return MTK_SIP_E_SUCCESS;
}

/*
 * VCOREFS_CONTROL START: let the DVFSRC follow the requests. With DVFS
 * disabled it stays at its top level.
 */
int spm_vcorefs_start(void)
{
	int ret = MTK_SIP_E_SUCCESS;

	spm_lock_get();

	if (!dvfsrc_ready) {
		ret = MTK_SIP_E_NOT_SUPPORTED;
	} else if (vcorefs_dvfs_enabled) {
		mmio_write_32(DVFSRC_SW_BW_4, 0U);
	}

	spm_lock_release();

	return ret;
}
