/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Microchip Technology Inc.
 *
 * Microchip PIC64-HPSC AppC boot status: OpenSBI is the only APP_STAT
 * writer of the partition, using the codes of the
 * microchip,pic64hpsc-boot-stat node.
 */

#include <libfdt.h>
#include <sbi/riscv_io.h>
#include <sbi/riscv_locks.h>
#include <sbi/sbi_console.h>
#include <sbi/sbi_error.h>
#include <sbi/sbi_string.h>
#include <sbi_utils/fdt/fdt_helper.h>
#include <microchip/p64h_boot_stat.h>

#define BOOT_STAT_COMPATIBLE		"microchip,pic64hpsc-boot-stat"
#define BOOT_STAT_MMODE_CODES		"microchip,mmode-boot-completed-codes"
#define BOOT_STAT_STAGE_CODES		"microchip,stage-boot-completed-codes"
#define BOOT_STAT_STAGE_NAMES		"microchip,stage-boot-completed-code-names"

#define BOOT_STAT_MAX_CORES		8
#define BOOT_STAT_CODES_PER_CORE	16
#define BOOT_STAT_BITS_PER_REG		8
#define BOOT_STAT_REGS_PER_CORE		2
#define BOOT_STAT_MAX_REGS		(BOOT_STAT_MAX_CORES * BOOT_STAT_REGS_PER_CORE)
#define BOOT_STAT_REG_SIZE		0x1000

struct p64h_boot_stat {
	bool enabled;
	u32 first_core;
	u32 reg_count;
	unsigned long reg_base[BOOT_STAT_MAX_REGS];
	u32 mmode_code_count;
	u32 mmode_codes[BOOT_STAT_MAX_CORES];
	bool stage_listed[P64H_BOOT_STAT_STAGE_COUNT];
	u32 stage_codes[P64H_BOOT_STAT_STAGE_COUNT];
};

static const char *const boot_stat_stage_names[P64H_BOOT_STAT_STAGE_COUNT] = {
	[P64H_BOOT_STAT_BOOTLOADER]	= "bootloader",
	[P64H_BOOT_STAT_HYPERVISOR]	= "hypervisor",
	[P64H_BOOT_STAT_SUPERVISOR]	= "supervisor",
	[P64H_BOOT_STAT_USER]		= "user",
};

static struct p64h_boot_stat boot_stat;
static spinlock_t boot_stat_lock = SPIN_LOCK_INITIALIZER;

static bool boot_stat_code_valid(u32 code)
{
	u32 core = code / BOOT_STAT_CODES_PER_CORE;

	return core < BOOT_STAT_MAX_CORES && core >= boot_stat.first_core &&
	       code / BOOT_STAT_BITS_PER_REG -
	       BOOT_STAT_REGS_PER_CORE * boot_stat.first_core < boot_stat.reg_count;
}

static void boot_stat_set_code(u32 code)
{
	unsigned long reg = boot_stat.reg_base[code / BOOT_STAT_BITS_PER_REG -
					       BOOT_STAT_REGS_PER_CORE * boot_stat.first_core];
	u32 mask = 1U << (code % BOOT_STAT_BITS_PER_REG);

	/* One hart's MMODE write can race another hart's ecall on the same register. */
	spin_lock(&boot_stat_lock);
	/* APP_STAT ignores byte accesses on silicon: a byte read returns 0, a byte write is dropped. */
	writel(readl((void *)reg) | mask, (void *)reg);
	spin_unlock(&boot_stat_lock);
}

/* A missing property gives no code; an empty or oversized one is invalid. */
static int boot_stat_read_codes(const void *fdt, int node, const char *prop,
				u32 *codes, u32 max_count, u32 *count)
{
	const fdt32_t *val;
	int len;
	u32 i;

	*count = 0;
	val = fdt_getprop(fdt, node, prop, &len);
	if (!val)
		return 0;
	if (len <= 0 || len % sizeof(fdt32_t) ||
	    len / sizeof(fdt32_t) > max_count)
		return SBI_EINVAL;

	*count = len / sizeof(fdt32_t);
	for (i = 0; i < *count; i++)
		codes[i] = fdt32_to_cpu(val[i]);

	return 0;
}

static int boot_stat_stage_index(const char *name)
{
	int stage;

	if (!name)
		return SBI_EINVAL;

	for (stage = 0; stage < P64H_BOOT_STAT_STAGE_COUNT; stage++)
		if (!sbi_strcmp(name, boot_stat_stage_names[stage]))
			return stage;

	return SBI_EINVAL;
}

static int boot_stat_read_stages(const void *fdt, int node)
{
	u32 codes[P64H_BOOT_STAT_STAGE_COUNT];
	int name_count, stage;
	u32 count, i;

	if (boot_stat_read_codes(fdt, node, BOOT_STAT_STAGE_CODES, codes,
				 P64H_BOOT_STAT_STAGE_COUNT, &count))
		return SBI_EINVAL;

	name_count = fdt_stringlist_count(fdt, node, BOOT_STAT_STAGE_NAMES);
	if (name_count == -FDT_ERR_NOTFOUND)
		name_count = 0;
	if (name_count < 0 || (u32)name_count != count)
		return SBI_EINVAL;

	for (i = 0; i < count; i++) {
		stage = boot_stat_stage_index(
			fdt_stringlist_get(fdt, node, BOOT_STAT_STAGE_NAMES, i, NULL));
		if (stage < 0 || boot_stat.stage_listed[stage])
			return SBI_EINVAL;

		boot_stat.stage_listed[stage] = true;
		boot_stat.stage_codes[stage] = codes[i];
	}

	return 0;
}

static int boot_stat_read_node(const void *fdt, int node)
{
	u64 addr, size;
	u32 i;

	while (boot_stat.reg_count < BOOT_STAT_MAX_REGS &&
	       !fdt_get_node_addr_size(fdt, node, boot_stat.reg_count, &addr, &size)) {
		/* Rejects the older layout of one 0x2000 window per core. */
		if (size != BOOT_STAT_REG_SIZE)
			return SBI_EINVAL;
		boot_stat.reg_base[boot_stat.reg_count++] = addr;
	}
	if (!fdt_get_node_addr_size(fdt, node, BOOT_STAT_MAX_REGS, NULL, NULL))
		return SBI_EINVAL;
	if (!boot_stat.reg_count || boot_stat.reg_count % BOOT_STAT_REGS_PER_CORE)
		return SBI_EINVAL;

	if (boot_stat_read_codes(fdt, node, BOOT_STAT_MMODE_CODES,
				 boot_stat.mmode_codes, BOOT_STAT_MAX_CORES,
				 &boot_stat.mmode_code_count) ||
	    !boot_stat.mmode_code_count)
		return SBI_EINVAL;

	if (boot_stat_read_stages(fdt, node))
		return SBI_EINVAL;

	boot_stat.first_core = boot_stat.mmode_codes[0] / BOOT_STAT_CODES_PER_CORE;

	for (i = 0; i < boot_stat.mmode_code_count; i++)
		if (!boot_stat_code_valid(boot_stat.mmode_codes[i]))
			return SBI_EINVAL;
	for (i = 0; i < P64H_BOOT_STAT_STAGE_COUNT; i++)
		if (boot_stat.stage_listed[i] &&
		    !boot_stat_code_valid(boot_stat.stage_codes[i]))
			return SBI_EINVAL;

	return 0;
}

int p64h_boot_stat_init(const void *fdt)
{
	int node = fdt_node_offset_by_compatible(fdt, -1, BOOT_STAT_COMPATIBLE);

	if (node < 0)
		return 0;

	if (!fdt_getprop(fdt, node, BOOT_STAT_MMODE_CODES, NULL) &&
	    !fdt_getprop(fdt, node, BOOT_STAT_STAGE_CODES, NULL))
		return 0;

	if (boot_stat_read_node(fdt, node)) {
		sbi_printf("%s: invalid %s node, boot stat disabled\n",
			   __func__, BOOT_STAT_COMPATIBLE);
		return SBI_EINVAL;
	}

	boot_stat.enabled = true;
	return 0;
}

void p64h_boot_stat_mmode_completed(u32 hartindex)
{
	if (boot_stat.enabled && hartindex < boot_stat.mmode_code_count)
		boot_stat_set_code(boot_stat.mmode_codes[hartindex]);
}

int p64h_boot_stat_set_stage(unsigned long stage)
{
	if (!boot_stat.enabled)
		return SBI_ENOTSUPP;
	if (stage >= P64H_BOOT_STAT_STAGE_COUNT)
		return SBI_EINVAL;
	if (!boot_stat.stage_listed[stage])
		return SBI_ENOTSUPP;

	boot_stat_set_code(boot_stat.stage_codes[stage]);
	return SBI_OK;
}

bool p64h_boot_stat_enabled(void)
{
	return boot_stat.enabled;
}
