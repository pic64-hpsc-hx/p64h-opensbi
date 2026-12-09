/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Microchip Technology Inc.
 *
 * Microchip PIC64-HPSC platform override.
 */

#include <libfdt.h>
#include <platform_override.h>
#include <sbi/riscv_asm.h>
#include <sbi/riscv_encoding.h>
#include <sbi/sbi_bitops.h>
#include <sbi/sbi_console.h>
#include <sbi/sbi_scratch.h>
#include <sbi_utils/fdt/fdt_driver.h>
#include <sbi_utils/fdt/fdt_helper.h>
#include <sbi_utils/mailbox/p64h_ipc.h>
#include <sbi_utils/p64h-rpmi/p64h_rpmi.h>
#include <microchip/p64h_boot_stat.h>
#include <microchip/p64h_sbi.h>

/*
 * The PIC64-HPSC timers and watchdogs can raise tile-local interrupts:
 * LEIP0-7 (bits 24-31) and LEIP8-23 (bits 48-63). OpenSBI only delegates
 * the standard S-mode interrupts, so delegate these ones to S-mode on every
 * hart. S-mode enables them in sie.
 */
#define P64H_LOCAL_IRQ_MASK	(GENMASK_ULL(31, 24) | GENMASK_ULL(63, 48))

#ifdef CONFIG_MICROCHIP_P64H_IPC_SBI
static const struct fdt_driver *const p64h_ipc_drivers[] = {
	&fdt_mailbox_p64h_ipc.driver,
	NULL
};

static void p64h_ipc_init(void)
{
	int rc;

	rc = fdt_driver_init_all(fdt_get_address(), p64h_ipc_drivers);
	if (rc)
		sbi_printf("%s: IPC channel probe failed (error %d)\n",
			   __func__, rc);
}
#else
static inline void p64h_ipc_init(void) { }
#endif

#ifdef CONFIG_MICROCHIP_P64H_SBI
static void p64h_ipc_sbi_init(void)
{
	int rc;

	p64h_ipc_init();

	rc = p64h_sbi_register();
	if (rc)
		sbi_printf("%s: SBI extension not registered (error %d)\n",
			   __func__, rc);
}
#else
static void p64h_ipc_sbi_init(void) { }
#endif

static int p64h_final_init(bool cold_boot)
{
	if (cold_boot) {
		/* Before the SBI extension, which is registered for boot stat too */
		p64h_boot_stat_init(fdt_get_address());
		p64h_ipc_sbi_init();

		/* RPMI is optional: without it, the version shows "---" */
		if (!p64h_rpmi_init(fdt_get_address()))
			p64h_rpmi_sysc_version_init();
	}

	csr_set(CSR_MIDELEG, P64H_LOCAL_IRQ_MASK);

	return generic_final_init(cold_boot);
}

/*
 * Linux makes the cold boot hart its boot CPU, and only the boot CPU
 * riscv,cpu-intc gets an IRQ domain. The DT routes the PIC64-HPSC
 * tile-local interrupts to the first enabled core, so that core has to
 * be the cold boot hart. Without a constraint the first hart to reach
 * sbi_init() wins the lottery.
 *
 * The "cold-boot-harts" property of /chosen/opensbi-config, when present,
 * keeps precedence. It is not used on its own because it is a fixed list:
 * with the listed CPU disabled in DT, no hart would be allowed to boot.
 */
static u32 p64h_coldboot_hartid = -1U;

static bool p64h_has_cold_boot_harts(const void *fdt)
{
	int chosen, config;

	chosen = fdt_path_offset(fdt, "/chosen");
	if (chosen < 0)
		return false;

	config = fdt_node_offset_by_compatible(fdt, chosen, "opensbi,config");
	if (config < 0)
		return false;

	return !!fdt_getprop(fdt, config, "cold-boot-harts", NULL);
}

static void p64h_coldboot_hart_init(const void *fdt)
{
	int cpus, cpu;
	u32 hartid;

	if (p64h_has_cold_boot_harts(fdt))
		return;

	cpus = fdt_path_offset(fdt, "/cpus");
	if (cpus < 0)
		return;

	fdt_for_each_subnode(cpu, fdt, cpus) {
		if (fdt_parse_hart_id(fdt, cpu, &hartid))
			continue;
		if (!fdt_node_is_enabled(fdt, cpu))
			continue;
		p64h_coldboot_hartid = hartid;
		return;
	}
}

static void p64h_print_details(void)
{
	u32 major, minor, patch;

	if (p64h_rpmi_sysc_version(&major, &minor, &patch))
		sbi_printf("Platform RPMI Version       : ---\n");
	else
		sbi_printf("Platform RPMI Version       : v%u.%u.%u\n",
			   major, minor, patch);
}

static bool p64h_cold_boot_allowed(u32 hartid)
{
	if (p64h_coldboot_hartid != -1U)
		return hartid == p64h_coldboot_hartid;

	return generic_cold_boot_allowed(hartid);
}

static void p64h_boot_completed(void)
{
	p64h_boot_stat_mmode_completed(current_hartindex());
}

static int p64h_platform_init(const void *fdt, int nodeoff,
			      const struct fdt_match *match)
{
	p64h_coldboot_hart_init(fdt);

	generic_platform_ops.cold_boot_allowed = p64h_cold_boot_allowed;
	generic_platform_ops.final_init = p64h_final_init;
	generic_platform_ops.print_details = p64h_print_details;
	generic_platform_ops.boot_completed = p64h_boot_completed;

	return 0;
}

static const struct fdt_match p64h_match[] = {
	{ .compatible = "microchip,p64h-dev" },
	{ },
};

const struct fdt_driver microchip_p64h = {
	.match_table = p64h_match,
	.init = p64h_platform_init,
};
