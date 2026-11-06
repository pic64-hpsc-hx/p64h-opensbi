/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Microchip Technology Inc.
 *
 * Microchip PIC64-HPSC platform override.
 */

#include <platform_override.h>

static int p64h_platform_init(const void *fdt, int nodeoff,
			      const struct fdt_match *match)
{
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
