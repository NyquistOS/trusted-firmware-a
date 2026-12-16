/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <errno.h>
#include <stdint.h>

#include <arch_helpers.h>
#include <drivers/console.h>
#include <lib/cassert.h>
#include <lib/utils.h>
#include <lib/xlat_tables/xlat_tables_v2.h>

#include <mtk_log.h>

CASSERT(sizeof(struct mtk_log_ctrl) <= MTK_LOG_CTRL_SIZE,
	assert_mtk_log_ctrl_size);

/*
 * The buffer is writable by the normal world: the ring buffer location, its
 * size and the write position are only ever taken from here.
 */
static struct {
	struct mtk_log_ctrl *ctrl;
	uint8_t *ring;
	uint32_t size;
	uint32_t wr;
	uint32_t total;
} mtk_log;

static int mtk_log_putc(int c, console_t *console)
{
	mtk_log.ring[mtk_log.wr] = (uint8_t)c;
	mtk_log.wr = (mtk_log.wr + 1U) % mtk_log.size;
	if (mtk_log.total != UINT32_MAX) {
		mtk_log.total++;
	}

	/* The character must be visible before the new write offset */
	dmbst();
	mtk_log.ctrl->write_offset = mtk_log.wr;
	mtk_log.ctrl->total_write_count = mtk_log.total;

	return c;
}

static void mtk_log_flush(console_t *console)
{
}

static console_t mtk_log_console = {
	.putc = mtk_log_putc,
	.flush = mtk_log_flush,
};

int mtk_log_register(uintptr_t base, size_t size)
{
	int ret;

	if (!IS_PAGE_ALIGNED(base) || !IS_PAGE_ALIGNED(size) ||
	    (size < MTK_LOG_MIN_SIZE) || (size > MTK_LOG_MAX_SIZE)) {
		return -EINVAL;
	}

	/* Non-cacheable, like the reader's mapping: no cache maintenance */
	ret = mmap_add_dynamic_region(base, base, size,
				      MT_NON_CACHEABLE | MT_RW | MT_NS);
	if (ret != 0) {
		return ret;
	}

	mtk_log.ctrl = (struct mtk_log_ctrl *)base;
	mtk_log.ring = (uint8_t *)(base + MTK_LOG_CTRL_SIZE);
	mtk_log.size = (uint32_t)(size - MTK_LOG_CTRL_SIZE);
	mtk_log.wr = 0U;
	mtk_log.total = 0U;

	zeromem(mtk_log.ctrl, MTK_LOG_CTRL_SIZE);
	mtk_log.ctrl->log_addr = base + MTK_LOG_CTRL_SIZE;
	mtk_log.ctrl->log_size = mtk_log.size;
	dmbst();

	mtk_log_console.base = base;
	mtk_log_console.flags = CONSOLE_FLAG_BOOT | CONSOLE_FLAG_RUNTIME |
				CONSOLE_FLAG_CRASH;

	(void)console_register(&mtk_log_console);

	return 0;
}
