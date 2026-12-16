/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Copyright (c) 2026 Microchip Technology Inc.
 */

#ifndef __P64H_RPMI_H__
#define __P64H_RPMI_H__

#include <sbi/sbi_error.h>
#include <sbi/sbi_types.h>

/*
 * Overall timeout of p64h_rpmi_request(), transfer error retries
 * included, in milliseconds
 */
#define P64H_RPMI_TIMEOUT_MS		10000

/* Response timeout of a request sent by p64h_rpmi_post(), in milliseconds */
#define P64H_RPMI_POST_TIMEOUT_MS	1000

/* p64h_rpmi_poll(): the response has not arrived yet */
#define P64H_RPMI_PENDING		1

/*
 * SysC transfer errors (rpmi_rc): the request was lost before the SysC
 * executed it, so it can be sent again.
 */
#define P64H_RPMI_ERR_CHECKSUM_MISMATCH		-65535
#define P64H_RPMI_ERR_TIMEOUT_DATA_DROPPED	-65533

static inline bool p64h_rpmi_xfer_error(s32 rpmi_rc)
{
	return rpmi_rc >= P64H_RPMI_ERR_CHECKSUM_MISMATCH &&
	       rpmi_rc <= P64H_RPMI_ERR_TIMEOUT_DATA_DROPPED;
}

/*
 * Request sent by p64h_rpmi_post(), owned by the caller. The transport
 * does not track it: there must be a single caller of p64h_rpmi_post()
 * and p64h_rpmi_poll(), which serializes its own calls (the MDIO MPXY
 * channel, under its lock).
 */
struct p64h_rpmi_post {
	u64 deadline;
	u16 grp;
	u16 token;
	u8 svc;
	bool active;
};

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

/*
 * Same as p64h_rpmi_request(), but a response is not an error: on success,
 * *rpmi_rc and *p64h_rc are the return codes of the SysC, and resp is
 * written only when both are 0. A response of another length than resp_len
 * is reported with *rpmi_rc = -1.
 */
int p64h_rpmi_request_rc(u16 grp, u8 svc, u32 id0, u32 id1, u32 id2,
			 const void *req, u32 req_len, void *resp, u32 resp_len,
			 s32 *rpmi_rc, u32 *p64h_rc);

/*
 * Send one request without waiting for its response, which is then
 * collected with p64h_rpmi_poll(). Returns SBI_ENOSPC if the request queue
 * is full. post is active on success, inactive otherwise.
 *
 * Never waits for a free slot. The deadline of the post is
 * P64H_RPMI_POST_TIMEOUT_MS after it is sent.
 *
 * Only one request can be outstanding: a request sent while a post is
 * outstanding (posted again, or with p64h_rpmi_request()) drops its
 * response, and the post then times out.
 */
int p64h_rpmi_post(u16 grp, u8 svc, u32 id0, u32 id1, u32 id2,
		   const void *req, u32 req_len, struct p64h_rpmi_post *post);

/*
 * Collect the response of a post, without waiting. Returns
 * P64H_RPMI_PENDING while it has not arrived, SBI_ETIMEDOUT once the
 * deadline of the post has passed, SBI_EINVALID_STATE if
 * post is not active, or 0 with the return codes and data as with
 * p64h_rpmi_request_rc(). A transfer error of the SysC is not retried: it
 * is returned in *rpmi_rc, and the request can be posted again. post is
 * inactive after any result but P64H_RPMI_PENDING.
 */
int p64h_rpmi_poll(struct p64h_rpmi_post *post, void *resp, u32 resp_len,
		   s32 *rpmi_rc, u32 *p64h_rc);

/* SYSTEM services (p64h_rpmi_services.c) */

/*
 * Read the SysC firmware version with GET_INFO and keep it. Only the first
 * call sends GET_INFO; later calls return its result.
 */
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
