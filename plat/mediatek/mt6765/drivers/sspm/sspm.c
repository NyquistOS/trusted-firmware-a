/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * SPM commands to the SSPM, the power management processor the preloader
 * starts.
 *
 * The SSPM firmware expects to be told about system suspend. MediaTek's
 * kernel tells it from its SPM driver, right before and after the SMC that
 * suspends; built without the SSPM, that driver sets the PMIC sleep voltages
 * itself instead. Left uninformed, the SSPM raises its watchdog event during
 * the first suspend and keeps it asserted, so that every later suspend wakes
 * up at once. Told, it sleeps along with the system, its SRAM included.
 *
 * BL31 sends the commands for an OS that only uses PSCI, on the pin of the
 * SSPM firmware's layout for SPM commands: eight slots from slot 2 of
 * mailbox 1, signalled by bit 1 of its IRQ registers, which the SSPM answers
 * on the same bit with its return value in the first slot. Nothing else uses
 * that pin then.
 *
 * Only the CPU that suspends or resumes the system runs this: it takes no
 * lock.
 */

#include <errno.h>

#include <common/debug.h>
#include <drivers/delay_timer.h>
#include <lib/cassert.h>
#include <lib/mmio.h>

#include <sspm.h>

#define SSPM_SPM_MBOX			U(1)
#define SSPM_SPM_SLOT			U(2)
#define SSPM_SPM_SLOTS			U(8)
#define SSPM_SPM_IRQ			BIT_32(1)

CASSERT((SSPM_SPM_SLOT + SSPM_SPM_SLOTS) <= SSPM_MBOX_SLOTS,
	assert_sspm_spm_pin_fits);

/* An SSPM that has not answered by then is not running */
#define SSPM_SPM_TIMEOUT_US		U(100000)

int sspm_spm_command(uint32_t cmd)
{
	uint64_t timeout;
	unsigned int i;
	int32_t ret;

	/* Drop an answer that came after an earlier command timed out */
	if ((mmio_read_32(SSPM_MBOX_OUT_IRQ(SSPM_SPM_MBOX)) &
	     SSPM_SPM_IRQ) != 0U) {
		WARN("SSPM: late answer to an SPM command\n");
		mmio_write_32(SSPM_MBOX_OUT_IRQ(SSPM_SPM_MBOX), SSPM_SPM_IRQ);
	}

	/* The command, then arguments the MT6765 firmware does not use */
	mmio_write_32(SSPM_MBOX_SLOT(SSPM_SPM_MBOX, SSPM_SPM_SLOT), cmd);
	for (i = 1U; i < SSPM_SPM_SLOTS; i++) {
		mmio_write_32(SSPM_MBOX_SLOT(SSPM_SPM_MBOX,
					     SSPM_SPM_SLOT + i), 0U);
	}
	mmio_write_32(SSPM_MBOX_IN_IRQ(SSPM_SPM_MBOX), SSPM_SPM_IRQ);

	timeout = timeout_init_us(SSPM_SPM_TIMEOUT_US);
	while ((mmio_read_32(SSPM_MBOX_OUT_IRQ(SSPM_SPM_MBOX)) &
		SSPM_SPM_IRQ) == 0U) {
		if (timeout_elapsed(timeout)) {
			ERROR("SSPM: no answer to SPM command %u\n", cmd);
			return -ETIMEDOUT;
		}
	}

	ret = (int32_t)mmio_read_32(SSPM_MBOX_SLOT(SSPM_SPM_MBOX,
						   SSPM_SPM_SLOT));
	mmio_write_32(SSPM_MBOX_OUT_IRQ(SSPM_SPM_MBOX), SSPM_SPM_IRQ);

	if (ret < 0) {
		ERROR("SSPM: SPM command %u failed: %d\n", cmd, ret);
		return -EIO;
	}

	return 0;
}
