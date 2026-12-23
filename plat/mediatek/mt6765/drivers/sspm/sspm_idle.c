/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * Power of the idle CPUs.
 *
 * No CPU of this SoC can remove its own power, and none may be awake to do it
 * for another one, nor to give it back. The SSPM does both, for the CPUs that
 * ask for it: it removes the power of a CPU once the CPU is in WFI, and
 * restores it when the GIC has an interrupt for the CPU, which then starts
 * from its reset vector. It does the same for a cluster, once all of its CPUs
 * are off and the last one has allowed it.
 *
 * The SSPM must know which CPUs are online, to tell when a cluster has none
 * left running. It must also leave the power controls alone while BL31 uses
 * them to turn a CPU on or off.
 */

#include <assert.h>
#include <errno.h>

#include <common/debug.h>
#include <drivers/delay_timer.h>
#include <lib/mmio.h>
#include <lib/utils_def.h>

#include <platform_def.h>
#include <sspm.h>
#include <sspm_idle.h>

/* One bit per CPU: signal the SSPM when the CPU is in WFI */
#define SSPM_ACAO_INT_SET		(SSPM_CFGREG_BASE + U(0x00d8))
#define ACAO_INT_STANDBYWFI(core_pos)	BIT_32(U(8) + (core_pos))

/* Slots of the mailbox: written by the AP */
#define IDLE_MBOX			U(3)
#define IDLE_CLUSTER_CAN_OFF(n)		SSPM_MBOX_SLOT(IDLE_MBOX, U(0) + (n))
#define IDLE_CLUSTER_FLUSHED(n)		SSPM_MBOX_SLOT(IDLE_MBOX, U(3) + (n))
#define IDLE_PAUSE			SSPM_MBOX_SLOT(IDLE_MBOX, U(6))
#define IDLE_ONLINE_CPUS		SSPM_MBOX_SLOT(IDLE_MBOX, U(7))
/* Written by the SSPM */
#define IDLE_STATE			SSPM_MBOX_SLOT(IDLE_MBOX, U(9))
#define IDLE_STATE_INIT			U(0)
#define IDLE_PAUSED			SSPM_MBOX_SLOT(IDLE_MBOX, U(13))

/* The SSPM first completes what it is doing, a few power switches at most */
#define IDLE_PAUSE_TIMEOUT_US		U(10000)

/* Whether the SSPM is there to power the CPUs up again */
bool sspm_idle_ready(void)
{
	return mmio_read_32(IDLE_STATE) != IDLE_STATE_INIT;
}

/* "cpus" has a bit for each CPU that is on, or being turned on or off */
void sspm_idle_set_online(uint32_t cpus)
{
	mmio_write_32(IDLE_ONLINE_CPUS, cpus);
}

static int set_pause(uint32_t pause)
{
	const uint64_t timeout = timeout_init_us(IDLE_PAUSE_TIMEOUT_US);

	mmio_write_32(IDLE_PAUSE, pause);
	while (mmio_read_32(IDLE_PAUSED) != pause) {
		if (timeout_elapsed(timeout)) {
			ERROR("SSPM: CPU idle did not %s\n",
			      (pause != 0U) ? "pause" : "resume");
			return -ETIMEDOUT;
		}
	}

	return 0;
}

/*
 * Keep the SSPM from switching the power of any CPU or cluster. The CPUs that
 * want to change state meanwhile wait until sspm_idle_resume().
 */
int sspm_idle_pause(void)
{
	int ret = set_pause(1U);

	if (ret != 0) {
		mmio_write_32(IDLE_PAUSE, 0U);
	}

	return ret;
}

void sspm_idle_resume(void)
{
	(void)set_pause(0U);
}

/*
 * Allow the SSPM to power down a cluster with its last CPU, or not any more.
 * To be allowed, the cluster must be out of coherency, with its L2 clean.
 */
void sspm_idle_allow_cluster_off(unsigned int cluster, bool allow)
{
	const uint32_t val = allow ? 1U : 0U;

	assert(cluster < PLATFORM_CLUSTER_COUNT);

	mmio_write_32(IDLE_CLUSTER_CAN_OFF(cluster), val);
	mmio_write_32(IDLE_CLUSTER_FLUSHED(cluster), val);
}

/*
 * Have the SSPM remove the power of this CPU at its next WFI. The CPU must
 * have its reset vector set and its GIC CPU interface disabled, so that it
 * leaves the WFI through its reset only.
 */
void sspm_idle_arm_cpu_off(unsigned int core_pos)
{
	assert(core_pos < PLATFORM_CORE_COUNT);

	mmio_write_32(SSPM_ACAO_INT_SET, ACAO_INT_STANDBYWFI(core_pos));
}
