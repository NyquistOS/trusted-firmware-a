/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Platform-monitor SMC service for the Trusty BL32 secure partition.
 *
 * Trusty runs here as the BL32 FF-A secure partition on the generic ARMv8
 * kernel platform, built with the ARM64_BOOT_PROTOCOL_X0_MEMSIZE boot protocol
 * and the SMC debug console (GENERIC_ARM64_DEBUG=SMC_DEBUG_PUTC). In that mode
 * the secure OS does not consume a device tree: it asks EL3 for its GIC
 * register bases, and it streams its console one character at a time, both over
 * fast SMCs that carry the "platform monitor" owning entity (61). In the
 * classic Trusty-on-TF-A design the Trusty secure payload dispatcher answered
 * these calls, but this platform runs the EL3 SPMC (SPD=spmd) and so has no such
 * dispatcher; without an answer Trusty reads a bogus GIC base and faults during
 * bring-up. This service answers exactly those two calls and nothing else.
 *
 * The console text is emitted through the standard EL3 console, which on this
 * SoC is the mtk_log DRAM ring (drivers/log/mtk_log.c) that the normal world
 * can read back, so the secure OS log is observable without a serial cable.
 */

#include <stdint.h>
#include <stdio.h>

#include <common/debug.h>
#include <common/runtime_svc.h>
#include <lib/smccc.h>
#include <lib/spinlock.h>

#include <platform_def.h>

/*
 * Trusty SMC function-id encoding (external/trusty/lk, lib/sm/smcall.h):
 *
 *   fid = (fastcall << 31) | (smc64 << 30) | ((entity & 0x3f) << 24)
 *         | (fn & 0xffff)
 *
 * Owning entity 61 is the "platform monitor". It sits in the Trusted-OS SMC
 * range (OEN 50..63), which a spmd-only build leaves unclaimed, so this file
 * registers a runtime service for it below.
 */
#define SMC_ENTITY_PLATFORM_MONITOR	U(61)

/* entity 61, fn 0, fast call, SMC32 */
#define SMC_FC_DEBUG_PUTC		U(0xBD000000)
/* entity 61, fn 1, fast call, SMC32 / SMC64 */
#define SMC_FC_GET_REG_BASE		U(0xBD000001)
#define SMC_FC64_GET_REG_BASE		U(0xFD000001)

/* x1 register selector for GET_REG_BASE (generic-arm64 platform/smc.h). */
#define SMC_GET_GIC_BASE_GICD		U(0)
#define SMC_GET_GIC_BASE_GICC		U(1)
#define SMC_GET_GIC_BASE_GICR		U(2)

static uint64_t plat_trusty_get_reg_base(uint32_t reg)
{
	switch (reg) {
	case SMC_GET_GIC_BASE_GICD:
		/* GIC-500 distributor. */
		return (uint64_t)MT_GIC_BASE;

	case SMC_GET_GIC_BASE_GICR:
		/* GIC-500 redistributor frames. */
		return (uint64_t)MT_GIC_RDIST_BASE;

	case SMC_GET_GIC_BASE_GICC:
		/*
		 * GIC-500 is a GICv3 interrupt controller: the CPU interface is
		 * reached through the ICC_* system registers and has no MMIO
		 * window. Trusty's GICv3 driver ignores this value, and its
		 * device-tree boot path hard-codes it to zero, so match that.
		 */
		return 0U;

	default:
		WARN("trusty: GET_REG_BASE for unknown reg %u\n", reg);
		return (uint64_t)SMC_UNK;
	}
}

/*
 * Buffer the secure console a line at a time and emit whole lines through the
 * EL3 console, prefixed so they are distinct from BL31's own messages in the
 * shared mtk_log ring. Serialised against itself so lines never interleave.
 */
static void plat_trusty_putc(unsigned char ch)
{
	static spinlock_t lock;
	static char line[128];
	static unsigned int len;
	unsigned int i;

	spin_lock(&lock);

	line[len] = (char)ch;
	len++;

	if ((ch == (unsigned char)'\n') || (len == sizeof(line))) {
		static const char prefix[] = "trusty| ";

		for (i = 0U; prefix[i] != '\0'; i++) {
			(void)putchar((int)(unsigned char)prefix[i]);
		}
		for (i = 0U; i < len; i++) {
			(void)putchar((int)(unsigned char)line[i]);
		}
		if (ch != (unsigned char)'\n') {
			(void)putchar((int)'\n');
		}
		len = 0U;
	}

	spin_unlock(&lock);
}

static uintptr_t plat_trusty_smc_handler(uint32_t smc_fid,
					 u_register_t x1,
					 u_register_t x2,
					 u_register_t x3,
					 u_register_t x4,
					 void *cookie,
					 void *handle,
					 u_register_t flags)
{
	(void)x2;
	(void)x3;
	(void)x4;
	(void)cookie;

	/*
	 * These calls are the private contract between BL31 and its own secure
	 * partition. A non-secure caller has no business here.
	 */
	if (is_caller_non_secure(flags) != 0) {
		SMC_RET1(handle, (u_register_t)SMC_UNK);
	}

	switch (smc_fid) {
	case SMC_FC_DEBUG_PUTC:
		plat_trusty_putc((unsigned char)x1);
		SMC_RET1(handle, 0U);

	case SMC_FC_GET_REG_BASE:
	case SMC_FC64_GET_REG_BASE:
		SMC_RET1(handle, plat_trusty_get_reg_base((uint32_t)x1));

	default:
		WARN("trusty: unknown platform-monitor smc 0x%x\n", smc_fid);
		SMC_RET1(handle, (u_register_t)SMC_UNK);
	}
}

/* Fast-call runtime service for the Trusty platform-monitor owning entity. */
DECLARE_RT_SVC(
	mediatek_trusty_pm,
	SMC_ENTITY_PLATFORM_MONITOR,
	SMC_ENTITY_PLATFORM_MONITOR,
	SMC_TYPE_FAST,
	NULL,
	plat_trusty_smc_handler
);
