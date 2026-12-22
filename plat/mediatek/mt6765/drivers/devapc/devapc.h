/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef DEVAPC_H
#define DEVAPC_H

#include <platform_def.h>

/*
 * Device APC of the infrastructure bus: for each bus domain, two permission
 * bits per slave, 16 slaves per register, one 0x100-byte bank per domain.
 */
#define DEVAPC_AO_INFRA_BASE		(IO_PHYS + U(0xe000))
#define DEVAPC_INFRA_APC(dom, slave)	(DEVAPC_AO_INFRA_BASE +		\
					 ((dom) * U(0x100)) +		\
					 (((slave) / U(16)) * U(4)))
#define DEVAPC_INFRA_APC_SHIFT(slave)	(((slave) % U(16)) * U(2))
#define DEVAPC_INFRA_SLAVE_NUM		U(151)
#define DEVAPC_DOMAIN_NUM		U(8)

/* Permissions */
#define DEVAPC_NO_PROTECTION		U(0)
#define DEVAPC_SEC_RW_ONLY		U(1)
#define DEVAPC_SEC_RW_NS_R		U(2)
#define DEVAPC_FORBIDDEN		U(3)

/* Bus domains, as the preloader assigns them */
#define DEVAPC_DOM_AP			U(0)
#define DEVAPC_DOM_MD			U(1)
#define DEVAPC_DOM_4			U(4)
#define DEVAPC_DOM_OTHERS		U(7)

/* Infrastructure slaves */
#define DEVAPC_SLAVE_SEJ		U(10)	/* hardware key engine */
#define DEVAPC_SLAVE_DEVAPC_AO_INFRA	U(14)
#define DEVAPC_SLAVE_DEVAPC_AO_MD	U(25)
#define DEVAPC_SLAVE_DEVAPC_AO_MM	U(28)
#define DEVAPC_SLAVE_TRNG		U(47)
#define DEVAPC_SLAVE_DX_CC		U(48)	/* Arm CryptoCell */
#define DEVAPC_SLAVE_EMI_MPU		U(65)

/* Secure-only clock gate control in INFRACFG_AO */
#define INFRA_AO_SEC_CG_CON0		(INFRACFG_AO_BASE + U(0xf84))
#define INFRA_AO_SEC_CG_CON1		(INFRACFG_AO_BASE + U(0xf88))
#define SEC_CG_CON0_SEJ			BIT_32(5)
#define SEC_CG_CON1_TRNG		BIT_32(9)
#define SEC_CG_CON1_DEVAPC		BIT_32(20)
#define SEC_CG_CON1_DEBUGSYS		BIT_32(24)
#define SEC_CG_CON1_DXCC_SEC_CORE	BIT_32(27)
#define SEC_CG_CON1_DXCC_AO		BIT_32(28)

void devapc_init(void);

#endif /* DEVAPC_H */
