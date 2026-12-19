/*
 * Copyright (c) 2026, Iscle. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <lib/mmio.h>
#include <lib/utils_def.h>

#include <devapc.h>

/*
 * Slaves that only the secure world may use. The preloader leaves every
 * slave open to every bus domain; these hold or guard key material and the
 * memory protection:
 *  - SEJ derives keys from the hardware unique key. The preloader derives
 *    the device keys that BL31 hands to the TEE with it; anyone who can
 *    drive it can derive them again.
 *  - The CryptoCell also has access to the hardware keys.
 *  - The TRNG seeds the secure world; BL31 serves it to Linux through the
 *    SMCCC TRNG interface.
 *  - The EMI MPU guards the secure memory, and the Device APC guards all of
 *    these: neither may be reconfigured from outside the secure world.
 * The AP gets secure-only access; the other bus masters get none, except
 * read access to the EMI MPU for the domain-4 master.
 */
struct devapc_slave {
	unsigned int slave;
	unsigned int dom_ap;
	unsigned int dom_md;
	unsigned int dom_4;
};

static const struct devapc_slave secure_slaves[] = {
	{ DEVAPC_SLAVE_DEVAPC_AO_INFRA, DEVAPC_SEC_RW_ONLY, DEVAPC_FORBIDDEN,
	  DEVAPC_FORBIDDEN },
	{ DEVAPC_SLAVE_DEVAPC_AO_MD, DEVAPC_SEC_RW_ONLY, DEVAPC_FORBIDDEN,
	  DEVAPC_FORBIDDEN },
	{ DEVAPC_SLAVE_DEVAPC_AO_MM, DEVAPC_SEC_RW_ONLY, DEVAPC_FORBIDDEN,
	  DEVAPC_FORBIDDEN },
	{ DEVAPC_SLAVE_SEJ, DEVAPC_SEC_RW_ONLY, DEVAPC_FORBIDDEN,
	  DEVAPC_FORBIDDEN },
	{ DEVAPC_SLAVE_TRNG, DEVAPC_SEC_RW_ONLY, DEVAPC_FORBIDDEN,
	  DEVAPC_FORBIDDEN },
	{ DEVAPC_SLAVE_DX_CC, DEVAPC_SEC_RW_ONLY, DEVAPC_FORBIDDEN,
	  DEVAPC_FORBIDDEN },
	{ DEVAPC_SLAVE_EMI_MPU, DEVAPC_SEC_RW_ONLY, DEVAPC_FORBIDDEN,
	  DEVAPC_SEC_RW_NS_R },
};

static void devapc_set(unsigned int dom, unsigned int slave,
		       unsigned int perm)
{
	mmio_clrsetbits_32(DEVAPC_INFRA_APC(dom, slave),
			   U(0x3) << DEVAPC_INFRA_APC_SHIFT(slave),
			   perm << DEVAPC_INFRA_APC_SHIFT(slave));
}

void devapc_init(void)
{
	unsigned int i;

	/*
	 * Keep the clocks of these blocks out of the normal world's reach
	 * first, so that it cannot gate them off under the secure world.
	 */
	mmio_setbits_32(INFRA_AO_SEC_CG_CON0, SEC_CG_CON0_SEJ);
	mmio_setbits_32(INFRA_AO_SEC_CG_CON1, SEC_CG_CON1_TRNG |
			SEC_CG_CON1_DEVAPC | SEC_CG_CON1_DXCC_SEC_CORE |
			SEC_CG_CON1_DXCC_AO);

	/*
	 * Backwards through the list, so the Device APC's own slaves, at its
	 * head, go last: from then on, only the secure world can change any
	 * of this.
	 */
	for (i = ARRAY_SIZE(secure_slaves); i > 0U; i--) {
		const struct devapc_slave *s = &secure_slaves[i - 1U];

		devapc_set(DEVAPC_DOM_MD, s->slave, s->dom_md);
		devapc_set(DEVAPC_DOM_4, s->slave, s->dom_4);
		devapc_set(DEVAPC_DOM_OTHERS, s->slave, DEVAPC_FORBIDDEN);
		devapc_set(DEVAPC_DOM_AP, s->slave, s->dom_ap);
	}
}
