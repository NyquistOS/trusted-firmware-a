/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef MTK_LOG_H
#define MTK_LOG_H

#include <stddef.h>
#include <stdint.h>

#include <lib/utils_def.h>

/*
 * BL31 log buffer in DRAM, in the layout read by MediaTek's Linux
 * "mediatek,atf_logger" driver: a control block followed by a ring buffer
 * of characters. BL31 writes the ring buffer, write_offset and
 * total_write_count; the reader consumes characters up to write_offset and
 * stores its own position in read_offset. total_write_count greater than
 * write_offset tells a reader that the ring has wrapped, since the ring is
 * not cleared at boot. BL31 never reads anything back from the buffer.
 */
#define MTK_LOG_CTRL_SIZE	U(512)
#define MTK_LOG_MIN_SIZE	(MTK_LOG_CTRL_SIZE + U(0x1000))
#define MTK_LOG_MAX_SIZE	U(0x100000)

struct mtk_log_ctrl {
	uint64_t log_addr;		/* physical address of the ring buffer */
	uint64_t log_size;		/* size of the ring buffer */
	uint32_t write_offset;		/* where BL31 writes the next character */
	uint32_t read_offset;		/* owned by the reader */
	uint64_t crash_log_addr;	/* not used, 0 */
	uint64_t crash_log_size;	/* not used, 0 */
	uint32_t total_write_count;	/* characters written, saturating */
	uint32_t crash_flag;		/* not used, 0 */
};

/*
 * Map the buffer at [base, base + size), which must be page aligned, and
 * register it as a console for the boot, runtime and crash states. Returns 0
 * on success.
 */
int mtk_log_register(uintptr_t base, size_t size);

#endif /* MTK_LOG_H */
