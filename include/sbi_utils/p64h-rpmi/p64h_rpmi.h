/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Copyright (c) 2026 Microchip Technology Inc.
 */

#ifndef __P64H_RPMI_H__
#define __P64H_RPMI_H__

#include <sbi/sbi_error.h>
#include <sbi/sbi_types.h>

#ifdef CONFIG_P64H_RPMI

/* RPMI client, shared memory transport (p64h_rpmi_shmem.c) */

/* Open the M-mode RPMI channel to the SysC (cold boot) */
int p64h_rpmi_init(const void *fdt);

/*
 * Send one request to the SysC and wait for its response (polling).
 * req/resp are the service data, without the RPMI header and metadata.
 */
int p64h_rpmi_request(u16 grp, u8 svc, u32 id0, u32 id1, u32 id2,
		      const void *req, u32 req_len, void *resp, u32 resp_len);

/* SYSTEM services (p64h_rpmi_services.c) */

/* Read the SysC firmware version with GET_INFO and keep it */
int p64h_rpmi_sysc_version_init(void);

/* SysC firmware version read by p64h_rpmi_sysc_version_init() */
int p64h_rpmi_sysc_version(u32 *major, u32 *minor, u32 *patch);

#else

static inline int p64h_rpmi_init(const void *fdt) { return SBI_ENODEV; }
static inline int p64h_rpmi_sysc_version_init(void) { return SBI_ENODEV; }
static inline int p64h_rpmi_sysc_version(u32 *major, u32 *minor, u32 *patch)
{
	return SBI_ENODEV;
}

#endif

#endif
