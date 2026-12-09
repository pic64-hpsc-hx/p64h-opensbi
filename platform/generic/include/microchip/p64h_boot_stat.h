/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Microchip Technology Inc.
 *
 * Microchip PIC64-HPSC AppC boot status (APP_STAT registers).
 */

#ifndef __MICROCHIP_P64H_BOOT_STAT_H__
#define __MICROCHIP_P64H_BOOT_STAT_H__

#include <sbi/sbi_error.h>
#include <sbi/sbi_types.h>

/*
 * Stage index of microchip,stage-boot-completed-code-names. Each stage is
 * set once per partition. The value is also the a0 argument of
 * SBI_EXT_P64H_BOOT_STATUS_SET.
 */
enum p64h_boot_stat_stage {
	P64H_BOOT_STAT_BOOTLOADER,
	P64H_BOOT_STAT_HYPERVISOR,
	P64H_BOOT_STAT_SUPERVISOR,
	P64H_BOOT_STAT_USER,
	P64H_BOOT_STAT_STAGE_COUNT,
};

#ifdef CONFIG_MICROCHIP_P64H_BOOT_STAT

int p64h_boot_stat_init(const void *fdt);

void p64h_boot_stat_mmode_completed(u32 hartindex);

int p64h_boot_stat_set_stage(unsigned long stage);

bool p64h_boot_stat_enabled(void);

#else

static inline int p64h_boot_stat_init(const void *fdt)
{
	return 0;
}

static inline void p64h_boot_stat_mmode_completed(u32 hartindex) { }

static inline int p64h_boot_stat_set_stage(unsigned long stage)
{
	return SBI_ENOTSUPP;
}

static inline bool p64h_boot_stat_enabled(void)
{
	return false;
}

#endif

#endif
