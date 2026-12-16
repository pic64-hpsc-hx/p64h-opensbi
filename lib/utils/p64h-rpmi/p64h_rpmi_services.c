// SPDX-License-Identifier: BSD-2-Clause
/*
 * Copyright (c) 2026 Microchip Technology Inc.
 *
 * PIC64-HPSC SysC RPMI services used by OpenSBI, on top of the RPMI
 * client (p64h_rpmi_request(), p64h_rpmi_shmem.c).
 *
 * To add a service: add its IDs and data layout to p64h_rpmi_defs.h
 * (values from p64h-sysc remote/include/generated/p64h_sysc_rpmi_defs.h
 * and remote/include/types/), add a function here that calls
 * p64h_rpmi_request(), and declare it in the matching section of
 * p64h_rpmi.h. The transport (p64h_rpmi_shmem.c) does not change.
 */

#include <sbi/sbi_console.h>
#include <sbi/sbi_error.h>
#include <sbi/sbi_string.h>
#include <sbi_utils/p64h-rpmi/p64h_rpmi.h>
#include <sbi_utils/p64h-rpmi/p64h_rpmi_defs.h>

/* SYSTEM GET_INFO response: too big for the OpenSBI stack */
static u8 p64h_rpmi_sys_info[P64H_SYS_INFO_SIZE];
static struct p64h_sys_fw_version p64h_rpmi_fw_version;
static bool p64h_rpmi_fw_version_valid;
/* GET_INFO was sent, and its result: a dead SysC costs one wait */
static bool p64h_rpmi_fw_version_attempted;
static int p64h_rpmi_fw_version_rc;

int p64h_rpmi_sysc_version_init(void)
{
	int rc;

	if (p64h_rpmi_fw_version_attempted)
		return p64h_rpmi_fw_version_rc;

	rc = p64h_rpmi_request(P64H_RPMI_SRVGRP_SYSTEM, P64H_SYS_GET_INFO,
			       0, 0, 0, NULL, 0, p64h_rpmi_sys_info,
			       sizeof(p64h_rpmi_sys_info));
	/* Not sent if the channel is not open: it can be tried again */
	if (rc == SBI_ENODEV)
		return rc;

	p64h_rpmi_fw_version_attempted = true;
	p64h_rpmi_fw_version_rc = rc;
	if (rc) {
		sbi_printf("%s: SysC GET_INFO failed (error %d)\n",
			   __func__, rc);
		return rc;
	}

	sbi_memcpy(&p64h_rpmi_fw_version,
		   p64h_rpmi_sys_info + P64H_SYS_INFO_FW_VERSION,
		   sizeof(p64h_rpmi_fw_version));
	p64h_rpmi_fw_version_valid = true;

	return 0;
}

int p64h_rpmi_sysc_version(u32 *major, u32 *minor, u32 *patch)
{
	if (!p64h_rpmi_fw_version_valid)
		return SBI_ENODEV;

	*major = p64h_rpmi_fw_version.major;
	*minor = p64h_rpmi_fw_version.minor;
	*patch = p64h_rpmi_fw_version.patch;

	return 0;
}
