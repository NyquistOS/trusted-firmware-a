/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <assert.h>
#include <string.h>

#include <arch_helpers.h>
#include <common/bl_common.h>
#include <common/debug.h>
#include <drivers/arm/gic.h>
#include <drivers/console.h>
#include <drivers/delay_timer.h>
#include <drivers/generic_delay_timer.h>
#include <drivers/ti/uart/uart_16550.h>
#include <lib/mmio.h>
#include <plat/arm/common/plat_arm.h>
#include <plat/common/platform.h>

#include <devapc.h>
#include <emi_mpu.h>
#include <mcucfg.h>
#include <md.h>
#include <mtk_boot_tag.h>
#include <mtk_log.h>
#include <mtspmc.h>
#include <plat_private.h>
#include <plat_tee.h>
#include <platform_def.h>
#include <pmic.h>
#include <rgu.h>
#include <spm.h>

/* Debug subsystem clock gate: MODULE_SW_CG_1, write 1 to gate */
#define INFRA_MODULE_SW_CG_1_SET	(INFRACFG_AO_BASE + U(0x88))
#define INFRA_CG_DEBUGSYS		BIT_32(24)

static entry_point_info_t bl33_ep_info;

/* Physical address of the preloader's struct mtk_bl_param */
static uintptr_t mtk_bl_param_addr;

static const uintptr_t gicr_frames[] = {
	MT_GIC_RDIST_BASE,
	0U
};

/*
 * Look up a boot tag. The list lives in the preloader handoff buffer, which
 * is mapped read-only; nothing outside of it is ever dereferenced.
 */
static const void *mtk_find_boot_tag(uintptr_t list, uint32_t tag,
				     size_t *payload_size)
{
	const uintptr_t end = MTK_PL_BOOTARG_BASE + MTK_PL_BOOTARG_SIZE;
	struct mtk_boot_tag_header hdr;
	uintptr_t p = list;

	if ((p < MTK_PL_BOOTARG_BASE) || (p >= end)) {
		return NULL;
	}

	while ((end - p) >= sizeof(hdr)) {
		size_t len;

		(void)memcpy(&hdr, (const void *)p, sizeof(hdr));
		len = (size_t)hdr.size * 4U;
		if ((len < sizeof(hdr)) || (len > (end - p))) {
			return NULL;
		}

		if (hdr.tag == tag) {
			*payload_size = len - sizeof(hdr);
			return (const void *)(p + sizeof(hdr));
		}

		p += len;
	}

	return NULL;
}

/* Read a boot tag made of a single 32-bit value */
static bool mtk_read_boot_tag_u32(uintptr_t list, uint32_t tag, uint32_t *val)
{
	const void *payload;
	size_t size;

	payload = mtk_find_boot_tag(list, tag, &size);
	if ((payload == NULL) || (size < sizeof(*val))) {
		return false;
	}

	(void)memcpy(val, payload, sizeof(*val));

	return true;
}

/*
 * Log to the buffer that the preloader reserves for BL31 ("atf-log-reserved"),
 * so that BL33 and the OS can read the BL31 messages.
 */
static void mtk_log_setup(struct mt6765_bl33_dt_info *dt_info)
{
	uint64_t base, size;

	if (mt6765_mblock_find(dt_info->mem_tag, dt_info->mem_tag_size,
			       "atf-log-reserved", &base, &size) != 0) {
		return;
	}

	if (mtk_log_register((uintptr_t)base, (size_t)size) != 0) {
		WARN("Cannot log to 0x%llx (0x%llx bytes)\n",
		     (unsigned long long)base, (unsigned long long)size);
		return;
	}

	dt_info->log_base = base;
	dt_info->log_size = size;
}

static uint32_t mtk_bl33_spsr(void)
{
	unsigned int el = el_implemented(2) != EL_IMPL_NONE ? MODE_EL2 :
							      MODE_EL1;

	return SPSR_64(el, MODE_SP_ELX, DISABLE_ALL_EXCEPTIONS);
}

/*
 * Fill in the BL33 entry point from the preloader handoff and build its
 * device tree. Returns non-zero if BL33 must not be started.
 */
static int mtk_parse_preloader_handoff(void)
{
	struct mt6765_bl33_dt_info dt_info = { 0 };
	struct mtk_bl_param param;
	struct mtk_boot_tag_gz_info gz;
	struct mtk_boot_tag_emi_info emi;
	struct mtk_tee_handoff tee = { 0 };
	const void *tag;
	size_t size;
	uintptr_t list, bl33;
	int ret;

	if ((mtk_bl_param_addr < MTK_PL_BOOTARG_BASE) ||
	    ((mtk_bl_param_addr + sizeof(param)) >
	     (MTK_PL_BOOTARG_BASE + MTK_PL_BOOTARG_SIZE))) {
		ERROR("Invalid preloader parameter address 0x%lx\n",
		      mtk_bl_param_addr);
		return -1;
	}

	(void)memcpy(&param, (const void *)mtk_bl_param_addr, sizeof(param));
	list = (uintptr_t)(uint32_t)param.bootarg_loc;
	bl33 = (uintptr_t)(uint32_t)param.bl33_start_addr;

	/*
	 * When the preloader also loaded GenieZone it passes the GZ entry as
	 * BL33. GZ is not used: enter the real BL33 directly at EL2.
	 */
	tag = mtk_find_boot_tag(list, MTK_BOOT_TAG_GZ_INFO, &size);
	if ((tag != NULL) && (size >= sizeof(gz))) {
		(void)memcpy(&gz, tag, sizeof(gz));
		if (gz.lk_addr != 0U) {
			bl33 = gz.lk_addr;
		}
	}

	if ((bl33 < DRAM_BASE) ||
	    ((bl33 >= TZRAM_BASE) && (bl33 < (TZRAM_BASE + TZRAM_SIZE)))) {
		ERROR("Invalid BL33 entry point 0x%lx\n", bl33);
		return -1;
	}

	dt_info.mem_tag = mtk_find_boot_tag(list, MTK_BOOT_TAG_MEM,
					    &dt_info.mem_tag_size);
	if (dt_info.mem_tag == NULL) {
		ERROR("No BOOT_TAG_MEM from the preloader\n");
		return -1;
	}

	mtk_log_setup(&dt_info);

	/* A broken BL32 costs the TEE, not the boot */
	(void)mtk_read_boot_tag_u32(list, MTK_BOOT_TAG_PART_NUM,
				    &tee.part_num);
	(void)mtk_read_boot_tag_u32(list, MTK_BOOT_TAG_PART_INFO,
				    &tee.part_info);
	tee.mem_tag = dt_info.mem_tag;
	tee.mem_tag_size = dt_info.mem_tag_size;
	if (mt6765_tee_setup(&tee) != 0) {
		ERROR("Starting without the BL32\n");
	}
	dt_info.has_bl32 = mt6765_tee_carveout_secure();

	tag = mtk_find_boot_tag(list, MTK_BOOT_TAG_EMI_INFO, &size);
	if ((tag != NULL) && (size >= sizeof(emi))) {
		(void)memcpy(&emi, tag, sizeof(emi));
		spm_fw_select(emi.dram_type, emi.freq_step[0]);
	} else {
		WARN("No BOOT_TAG_EMI_INFO: the SPM firmware cannot be used\n");
	}

	dt_info.has_boot_mode = mtk_read_boot_tag_u32(list,
						      MTK_BOOT_TAG_BOOT_MODE,
						      &dt_info.boot_mode);
	dt_info.has_boot_reason = mtk_read_boot_tag_u32(list,
							MTK_BOOT_TAG_BOOT_REASON,
							&dt_info.boot_reason);

	ret = mt6765_bl33_fdt_create((void *)MTK_BL33_FDT_BASE,
				     MTK_BL33_FDT_SIZE, &dt_info);
	if (ret != 0) {
		ERROR("Cannot create the BL33 device tree (%d)\n", ret);
		return -1;
	}

	bl33_ep_info.pc = bl33;
	bl33_ep_info.spsr = mtk_bl33_spsr();
	bl33_ep_info.args.arg0 = MTK_BL33_FDT_BASE;

	return 0;
}

void bl31_early_platform_setup2(u_register_t arg0, u_register_t arg1,
				u_register_t arg2, u_register_t arg3)
{
#if MT6765_CONSOLE
	static console_t console;

	console_16550_register(UART0_BASE, UART_CLOCK, UART_BAUDRATE, &console);
#endif

	/* The preloader runs in AArch32: the upper halves are UNKNOWN */
	mtk_bl_param_addr = (uintptr_t)(uint32_t)arg0;

	SET_PARAM_HEAD(&bl33_ep_info, PARAM_EP, VERSION_1, 0);
	SET_SECURITY_STATE(bl33_ep_info.h.attr, NON_SECURE);

	gic_set_gicr_frames(gicr_frames);
}

/* The redistributors need no platform setup before they are woken up */
void plat_gic_pre_pcpu_init(unsigned int cpu_idx)
{
}

void bl31_plat_arch_setup(void)
{
	plat_mtk_cci_init();
	plat_mtk_cci_enable();
	plat_mtk_enable_scu(read_mpidr());

	plat_configure_mmu_el3();

	/* Early, so that the log buffer gets the BL31 banner */
	if (mtk_parse_preloader_handoff() != 0) {
		panic();
	}
}

/*
 * MCUSYS settings that MediaTek's BL31 applies at boot and that the later
 * stages depend on. Applied again on resume from system suspend.
 */
void mt6765_mcusys_init(void)
{
	unsigned int i;

	/*
	 * Linux owns the interrupt polarity inverters: its
	 * "mediatek,mt6577-sysirq" driver programs INT_POL_CTLn for every
	 * active-low or falling-edge SPI. Drop the secure-only protection so
	 * that its writes take effect.
	 */
	for (i = 0U; i < MCUCFG_NR_INT_POL_CTL; i++) {
		mmio_write_32(MCUCFG_SEC_POL_CTL_EN0 + (i * 4U), 0U);
	}

	/*
	 * Let all eight CPUs take part in 1-of-N SPI distribution, under
	 * software control, so that SPIs routed with GICD_IROUTER.IRM == 1
	 * behave as the GIC architecture describes. Linux on this SoC routes
	 * every SPI to a single CPU (IRM == 0) and is not affected.
	 */
	mmio_clrsetbits_32(MCUCFG_GIC_INT_MASK,
			   GIC500_ACTIVE_SEL_MASK | GIC500_ACTIVE_CPU_MASK,
			   GIC500_ACTIVE_SEL_SW |
			   (U(0xff) << GIC500_ACTIVE_CPU_SHIFT));

	/* Buffer the CPU writes to DRAM, as MediaTek's BL31 does */
	mmio_write_32(MCUCFG_EMI_WFIFO, MCUCFG_EMI_WFIFO_EN);
}

/*
 * Gate the clock of the debug subsystem, which carries the external debug
 * interface of the CPUs, and keep the gate out of the normal world's reach.
 *
 * The preloader leaves the clock running. A debug master outside the CPUs then
 * attaches to CPU0 whenever its cluster powers up again after a system suspend:
 * through CPU0's cross trigger interface it halts the CPU, about a millisecond
 * later. Nothing resumes the CPU, and the system hangs until the watchdog
 * resets it. The master does not go through the Device APC, so that cannot keep
 * it out.
 *
 * Self-hosted debug (breakpoints, watchpoints, the PMU) uses system registers
 * and does not need this clock.
 */
static void mt6765_debugsys_disable(void)
{
	mmio_write_32(INFRA_MODULE_SW_CG_1_SET, INFRA_CG_DEBUGSYS);
	mmio_setbits_32(INFRA_AO_SEC_CG_CON1, SEC_CG_CON1_DEBUGSYS);
}

void bl31_platform_setup(void)
{
	mt_timer_init();
	generic_delay_timer_init();

	emi_mpu_init();
	devapc_init();
	mt6765_debugsys_disable();
	mt6765_mcusys_init();
	spmc_init();
	md_power_off();
	spm_init();
	mt6357_vcore_sleep_init();
}

void bl31_plat_runtime_setup(void)
{
	/*
	 * The preloader leaves the watchdog running (10 s). Kick it once so
	 * BL33 gets the full period to take it over.
	 */
	rgu_wdt_kick();

	console_switch_state(CONSOLE_FLAG_RUNTIME);
}

entry_point_info_t *bl31_plat_get_next_image_ep_info(uint32_t type)
{
	assert(sec_state_is_valid(type));

	if (type == NON_SECURE) {
		return &bl33_ep_info;
	}

	return mt6765_tee_ep_info();
}
