#
# Copyright (c) 2026, Iscle. All rights reserved.
#
# SPDX-License-Identifier: BSD-3-Clause
#

MTK_PLAT	:=	plat/mediatek
MTK_PLAT_SOC	:=	${MTK_PLAT}/${PLAT}

# Register UART0 (0x11002000) as console. Off by default: the device has no
# accessible UART and printing slows the boot down.
MT6765_CONSOLE	?=	0
$(eval $(call assert_boolean,MT6765_CONSOLE))
$(eval $(call add_define,MT6765_CONSOLE))

include lib/libfdt/libfdt.mk
include lib/xlat_tables_v2/xlat_tables.mk

USE_GIC_DRIVER		:=	3

# The BL31 log buffer is only known once the preloader handoff is parsed
PLAT_XLAT_TABLES_DYNAMIC	:=	1
$(eval $(call add_define,PLAT_XLAT_TABLES_DYNAMIC))

PLAT_INCLUDES	:=	-I${MTK_PLAT}/common/				\
			-I${MTK_PLAT}/include/				\
			-I${MTK_PLAT}/drivers/rng/${PLAT}/		\
			-I${MTK_PLAT_SOC}/drivers/devapc/		\
			-I${MTK_PLAT_SOC}/drivers/emi_mpu/		\
			-I${MTK_PLAT_SOC}/drivers/log/			\
			-I${MTK_PLAT_SOC}/drivers/md/			\
			-I${MTK_PLAT_SOC}/drivers/pmic/			\
			-I${MTK_PLAT_SOC}/drivers/spm/			\
			-I${MTK_PLAT_SOC}/drivers/spmc/			\
			-I${MTK_PLAT_SOC}/drivers/sspm/			\
			-I${MTK_PLAT_SOC}/drivers/wdt/			\
			-I${MTK_PLAT_SOC}/include/

PLAT_BL_COMMON_SOURCES	:=	${XLAT_TABLES_LIB_SRCS}			\
				plat/common/aarch64/crash_console_helpers.S \
				plat/common/plat_psci_common.c

BL31_SOURCES	+=	common/fdt_fixup.c				\
			common/fdt_wrappers.c				\
			drivers/arm/cci/cci.c				\
			drivers/delay_timer/delay_timer.c		\
			drivers/delay_timer/generic_delay_timer.c	\
			lib/cpus/aarch64/cortex_a53.S			\
			${MTK_PLAT}/common/mtk_plat_common.c		\
			${MTK_PLAT}/common/mtk_sip_svc.c		\
			${MTK_PLAT}/drivers/pmic_wrap/pmic_wrap_init.c	\
			${MTK_PLAT}/drivers/rng/rng.c			\
			${MTK_PLAT}/drivers/rng/${PLAT}/rng_plat.c	\
			${MTK_PLAT_SOC}/aarch64/plat_helpers.S		\
			${MTK_PLAT_SOC}/aarch64/platform_common.c	\
			${MTK_PLAT_SOC}/bl31_plat_setup.c		\
			${MTK_PLAT_SOC}/drivers/devapc/devapc.c		\
			${MTK_PLAT_SOC}/drivers/emi_mpu/emi_mpu.c	\
			${MTK_PLAT_SOC}/drivers/log/mtk_log.c		\
			${MTK_PLAT_SOC}/drivers/md/md.c			\
			${MTK_PLAT_SOC}/drivers/pmic/pmic.c		\
			${MTK_PLAT_SOC}/drivers/spm/spm.c		\
			${MTK_PLAT_SOC}/drivers/spm/spm_fw.c		\
			${MTK_PLAT_SOC}/drivers/spm/spm_suspend.c	\
			${MTK_PLAT_SOC}/drivers/spm/spm_vcorefs.c	\
			${MTK_PLAT_SOC}/drivers/spmc/mtspmc.c		\
			${MTK_PLAT_SOC}/drivers/sspm/sspm.c		\
			${MTK_PLAT_SOC}/drivers/sspm/sspm_idle.c	\
			${MTK_PLAT_SOC}/drivers/timer/mt_timer.c	\
			${MTK_PLAT_SOC}/drivers/wdt/rgu.c		\
			${MTK_PLAT_SOC}/plat_fdt.c			\
			${MTK_PLAT_SOC}/plat_pm.c			\
			${MTK_PLAT_SOC}/plat_sip_calls.c		\
			${MTK_PLAT_SOC}/plat_topology.c

# The CPUs have no SVE
ENABLE_SVE_FOR_NS	:=	0

# Trusty as the BL32: an FF-A secure partition under the EL3 SPMC, built with
#   SPD=spmd SPMC_AT_EL3=1 SPMD_SPM_AT_SEL2=0 BL32=<Trusty lk.bin>
# Trusty is built on its own and goes into the tee partition as a second
# part image, "atf_dram", signed like BL31's (docs/plat/mt6765.rst);
# tools/mk_tee_img.py wraps only BL31. BL32 only stops the SPMC from building
# its Test Secure Payload, which the SPD makefiles decide before they read
# this one.
ifeq (${SPMC_AT_EL3},1)
ifneq (${SPD},spmd)
$(error SPMC_AT_EL3 on ${PLAT} needs SPD=spmd)
endif
# Trusty uses the FP and SIMD registers, and so does the normal world
CTX_INCLUDE_FPREGS	:=	1
BL31_SOURCES	+=	common/uuid.c					\
			${MTK_PLAT_SOC}/plat_spmc.c			\
			${MTK_PLAT_SOC}/plat_tee.c			\
			${MTK_PLAT_SOC}/plat_trusty_smc.c
endif

ifeq (${MT6765_CONSOLE},1)
BL31_SOURCES	+=	drivers/ti/uart/aarch64/16550_console.S
endif

# The stock preloader enters BL31 through a warm reset of CPU0 straight
# into AArch64 EL3, with x0 pointing at its parameters.
RESET_TO_BL31			:=	1
PROGRAMMABLE_RESET_ADDRESS	:=	1
COLD_BOOT_SINGLE_CPU		:=	1

SEPARATE_CODE_AND_RODATA	:=	1

# SMCCC TRNG interface, backed by the SoC's TRNG
TRNG_SUPPORT			:=	1

# Cortex-A53 errata with a CPU or toolchain workaround
ERRATA_A53_826319	:=	1
ERRATA_A53_835769	:=	1
ERRATA_A53_836870	:=	1
ERRATA_A53_843419	:=	1
ERRATA_A53_855873	:=	1
ERRATA_A53_1530924	:=	1

