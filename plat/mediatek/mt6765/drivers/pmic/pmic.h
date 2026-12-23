/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef PMIC_H
#define PMIC_H

#include <lib/utils_def.h>

/* MT6357 registers */
#define MT6357_TMA_KEY_ADDR		U(0x03ae)
#define MT6357_PWRHOLD_ADDR		U(0x0a08)
#define MT6357_SMART_RST_ADDR		U(0x0a2c)
#define MT6357_SDN_DLY_ADDR		U(0x0a3c)
#define MT6357_VCORE_OP_EN_SET_ADDR	U(0x1512)
#define MT6357_VCORE_OP_CFG_SET_ADDR	U(0x1518)

#define MT6357_TMA_KEY			U(0x9ca8)
#define MT6357_RG_PWRHOLD		BIT_32(0)
#define MT6357_RG_SMART_RST_SDN_EN	BIT_32(12)
#define MT6357_RG_SMART_RST_MODE	BIT_32(13)
#define MT6357_RG_SDN_DLY_ENB		BIT_32(9)
#define MT6357_OP_HW0			BIT_32(1)

void mt6357_disable_smart_reset(void);
void mt6357_vcore_sleep_init(void);
void __dead2 mt6357_power_off(void);

#endif /* PMIC_H */
