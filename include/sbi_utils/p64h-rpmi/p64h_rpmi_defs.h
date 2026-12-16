/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Copyright (c) 2026 Microchip Technology Inc.
 *
 * IDs and data layouts of the PIC64-HPSC SysC RPMI services used by
 * OpenSBI. The values come from the Microchip SysC RPMI library
 * (p64h-sysc remote/include/generated/p64h_sysc_rpmi_defs.h and
 * remote/include/types/).
 */

#ifndef __P64H_RPMI_DEFS_H__
#define __P64H_RPMI_DEFS_H__

#include <sbi/sbi_types.h>

/* Service groups */
#define P64H_RPMI_SRVGRP_ID_BASE	0xa000
#define P64H_RPMI_SRVGRP_SYSTEM		(P64H_RPMI_SRVGRP_ID_BASE + 1)
#define P64H_RPMI_SRVGRP_PSM		(P64H_RPMI_SRVGRP_ID_BASE + 2)
#define P64H_RPMI_SRVGRP_TRACE		(P64H_RPMI_SRVGRP_ID_BASE + 3)
#define P64H_RPMI_SRVGRP_DDR		(P64H_RPMI_SRVGRP_ID_BASE + 4)
#define P64H_RPMI_SRVGRP_SERDES		(P64H_RPMI_SRVGRP_ID_BASE + 5)
#define P64H_RPMI_SRVGRP_LSIO		(P64H_RPMI_SRVGRP_ID_BASE + 6)
#define P64H_RPMI_SRVGRP_SWITCH		(P64H_RPMI_SRVGRP_ID_BASE + 7)
#define P64H_RPMI_SRVGRP_TEST		(P64H_RPMI_SRVGRP_ID_BASE + 8)
#define P64H_RPMI_SRVGRP_RAS_EM		(P64H_RPMI_SRVGRP_ID_BASE + 9)
#define P64H_RPMI_SRVGRP_RAS_ER		(P64H_RPMI_SRVGRP_ID_BASE + 10)
#define P64H_RPMI_SRVGRP_RAS_HEALTH	(P64H_RPMI_SRVGRP_ID_BASE + 11)
#define P64H_RPMI_SRVGRP_RAS_ERRINJ	(P64H_RPMI_SRVGRP_ID_BASE + 12)
#define P64H_RPMI_SRVGRP_CRYPTO		(P64H_RPMI_SRVGRP_ID_BASE + 13)
#define P64H_RPMI_SRVGRP_DEBUG		(P64H_RPMI_SRVGRP_ID_BASE + 14)
#define P64H_RPMI_SRVGRP_NVM		(P64H_RPMI_SRVGRP_ID_BASE + 15)
#define P64H_RPMI_SRVGRP_NMRA		(P64H_RPMI_SRVGRP_ID_BASE + 16)
#define P64H_RPMI_SRVGRP_PCIE		(P64H_RPMI_SRVGRP_ID_BASE + 17)
#define P64H_RPMI_SRVGRP_GPIO_MUX	(P64H_RPMI_SRVGRP_ID_BASE + 18)
#define P64H_RPMI_SRVGRP_MDIO		(P64H_RPMI_SRVGRP_ID_BASE + 19)

/* SYSTEM services */
#define P64H_SYS_GET_INFO		2

/*
 * SYSTEM GET_INFO response (p64h_sysc_sys_info_t): only the SysC firmware
 * version is used by OpenSBI.
 */
#define P64H_SYS_INFO_SIZE		0x560
#define P64H_SYS_INFO_FW_VERSION	0x4c0

struct p64h_sys_fw_version {
	u32 major;
	u32 minor;
	u32 patch;
};

#endif
