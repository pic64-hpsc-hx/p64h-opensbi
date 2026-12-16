/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Microchip Technology Inc.
 *
 * MPXY driver for the Microchip PIC64-HPSC RPMI MDIO service group.
 *
 * The MDIO buses are owned by the System Controller. S-mode software
 * reaches them through an MPXY channel which OpenSBI implements
 * directly on top of the p64h RPMI client (p64h_rpmi_post() and
 * p64h_rpmi_poll()): each MPXY message is sent to the System Controller
 * RPMI MDIO service group over the OpenSBI M-mode RPMI channel. No
 * mailbox controller is involved.
 *
 * MPXY message data:
 * - Request: {u32 id0, id1, id2} little-endian, optionally padded to
 *   16 bytes. MPXY message ID == RPMI service ID.
 * - Response: {s32 rpmi_rc, s32 p64h_rc} little-endian, followed by
 *   the service payload (one u16 for READ/MMD_READ, u16[cnt] for
 *   MMD_READ_INC, nothing otherwise).
 *
 * Error reporting:
 * - Request completed: {0, 0} + payload, SBI_OK.
 * - System Controller error: {rpmi_rc, p64h_rc} as received, no
 *   payload, SBI_OK, so that S-mode sees the RPMI and p64h_err_t codes.
 *   A response of an unexpected length is reported as rpmi_rc == -1.
 * - Client timeout: no response, SBI_ETIMEDOUT.
 * - Any other client error: no response, the SBI error.
 *
 * A request is always posted, so that OpenSBI never waits in M-mode
 * for the System Controller:
 * - POST: send without response, MPXY message ID == service ID. OpenSBI
 *   enqueues the request with p64h_rpmi_post() and returns at once:
 *   SBI_OK, or SBI_EIO when it could not be enqueued (request queue
 *   full, it never waits for a free slot).
 * - GET_RESP: send with response, MPXY message ID
 *   P64H_RPMI_MDIO_MPXY_MSG_RESP_GET, request {u32 service ID}
 *   little-endian. It never waits (p64h_rpmi_poll()) and returns SBI_OK
 *   with:
 *   - {RPMI_ERR_BUSY, P64H_RPMI_MDIO_RC_PENDING}: the response has not
 *     arrived yet.
 *   - The response of the request, as above, once it has completed.
 *   - {RPMI_ERR_NO_DATA, P64H_RPMI_MDIO_RC_NO_DATA}: no POST is
 *     outstanding, or it is for another service.
 *   or SBI_ETIMEDOUT once P64H_RPMI_POST_TIMEOUT_MS has elapsed since
 *   the POST, or another client error as above.
 * A send with response of a service ID (synchronous request) is
 * refused with SBI_ENOTSUPP: it would hold the channel and RPMI locks
 * while waiting for the System Controller.
 *
 * The pending state is in the response data because MPXY reports most
 * errors to S-mode as SBI_ERR_FAILED. The p64h_rc markers are never
 * returned by the System Controller, so S-mode can tell them from a
 * System Controller response.
 *
 * A transfer error of the System Controller (the request was lost
 * before it was executed) is not reported at once: GET_RESP posts the
 * same request again, up to P64H_RPMI_MDIO_XFER_RETRIES times and only
 * before the deadline of the first POST, and reports it as pending
 * meanwhile. After the last retry, or past the deadline, the transfer
 * error is returned as a System Controller error.
 *
 * Only one POST is outstanding per channel: a new POST supersedes the
 * outstanding one, whose late response is then discarded.
 *
 * The RPMI message protocol attributes are defined locally: the
 * mainline <sbi_utils/mpxy/fdt_mpxy_rpmi_mbox.h> is the interface of
 * the mailbox based MPXY RPMI drivers, which this channel does not use.
 */

#include <libfdt.h>
#include <sbi/riscv_locks.h>
#include <sbi/sbi_byteorder.h>
#include <sbi/sbi_error.h>
#include <sbi/sbi_heap.h>
#include <sbi/sbi_mpxy.h>
#include <sbi/sbi_string.h>
#include <sbi/sbi_timer.h>
#include <sbi_utils/fdt/fdt_driver.h>
#include <sbi_utils/mailbox/rpmi_msgprot.h>
#include <sbi_utils/p64h-rpmi/p64h_rpmi.h>
#include <sbi_utils/p64h-rpmi/p64h_rpmi_defs.h>

/** RPMI version encoding, as RPMI_VERSION() of rpmi_msgprot.h */
#define P64H_MDIO_RPMI_VERSION(__major, __minor)	\
	(((__major) << 16) | (__minor))

/** MPXY RPMI message protocol attribute IDs, as in fdt_mpxy_rpmi_mbox.h */
enum p64h_mdio_rpmi_attr_id {
	P64H_MDIO_RPMI_ATTR_SERVICEGROUP_ID = SBI_MPXY_ATTR_MSGPROTO_ATTR_START,
	P64H_MDIO_RPMI_ATTR_SERVICEGROUP_VERSION,
	P64H_MDIO_RPMI_ATTR_IMPL_ID,
	P64H_MDIO_RPMI_ATTR_IMPL_VERSION,
	P64H_MDIO_RPMI_ATTR_MAX_ID
};

/**
 * MPXY RPMI message protocol attributes. Order of the fields must
 * follow enum p64h_mdio_rpmi_attr_id.
 */
struct p64h_mdio_rpmi_attrs {
	u32 servicegrp_id;
	u32 servicegrp_ver;
	u32 impl_id;
	u32 impl_ver;
};

/** PIC64-HPSC RPMI MDIO service IDs */
enum p64h_rpmi_mdio_service_id {
	P64H_RPMI_MDIO_SRV_MDC_CFG = 0x01,
	P64H_RPMI_MDIO_SRV_READ = 0x02,
	P64H_RPMI_MDIO_SRV_WRITE = 0x03,
	P64H_RPMI_MDIO_SRV_MMD_READ = 0x04,
	P64H_RPMI_MDIO_SRV_MMD_READ_INC = 0x05,
	P64H_RPMI_MDIO_SRV_MMD_WRITE = 0x06,
	/* Not implemented by the System Controller, not exposed */
	P64H_RPMI_MDIO_SRV_MMD_WRITE_INC = 0x07,
};

/**
 * MPXY message ID which polls the response of a POST. Handled by
 * OpenSBI, never forwarded to the System Controller.
 */
#define P64H_RPMI_MDIO_MPXY_MSG_RESP_GET	0xFF

/** GET_RESP p64h_rc markers, never returned by the System Controller */
#define P64H_RPMI_MDIO_RC_PENDING	0xFFFF0001u
#define P64H_RPMI_MDIO_RC_NO_DATA	0xFFFF0002u

/** Re-posts of a request after a System Controller transfer error */
#define P64H_RPMI_MDIO_XFER_RETRIES	3

/**
 * Request: three generic little-endian u32 identifiers. id0 is the
 * MDIO bus; id1/id2 encode PHY, MMD, count, register and value.
 */
struct p64h_rpmi_mdio_req {
	u32 id0;
	u32 id1;
	u32 id2;
};

/**
 * Length of the request as sent by the System Controller RPMI client,
 * which pads the request to an 8-byte boundary.
 */
#define P64H_RPMI_MDIO_REQ_PADDED_LEN	16

/** Response metadata which starts every response */
struct p64h_rpmi_mdio_resp {
	s32 rpmi_rc;
	s32 p64h_rc;
};

/** Maximum register count of MMD_READ_INC, in id1 bits [23:16] */
#define P64H_RPMI_MDIO_READ_INC_MAX	64

/**
 * Largest message: the MMD_READ_INC response. Keeping it below
 * PAGE_SIZE keeps the MPXY shared memory at its PAGE_SIZE default:
 * sbi_mpxy_register_channel() grows the shared memory size to a larger
 * msg_data_maxlen, rounded up to PAGE_SIZE, for all channels.
 */
#define P64H_RPMI_MDIO_MSG_MAXLEN					\
	(sizeof(struct p64h_rpmi_mdio_resp) +				\
	 P64H_RPMI_MDIO_READ_INC_MAX * sizeof(u16))

/** MPXY channel instance, one per DT node */
struct p64h_mdio_mpxy {
	struct sbi_mpxy_channel channel;
	struct p64h_mdio_rpmi_attrs msgprot_attrs;
	/*
	 * Protects the outstanding POST state below. The channel is the
	 * single caller of p64h_rpmi_post() and p64h_rpmi_poll(): the post
	 * slot is not shared with any other user of the RPMI client.
	 */
	spinlock_t lock;
	struct p64h_rpmi_post post;
	/* Response payload size of the outstanding POST */
	u32 post_payload;
	/* Request of the outstanding POST, kept to post it again */
	struct p64h_rpmi_mdio_req post_req;
	/* Re-posts of the outstanding POST after a transfer error */
	u32 post_retries;
};

static int p64h_mdio_read_attributes(struct sbi_mpxy_channel *channel,
				     u32 *outmem, u32 base_attr_id,
				     u32 attr_count)
{
	struct p64h_mdio_mpxy *mdio =
		container_of(channel, struct p64h_mdio_mpxy, channel);
	u32 *attr_array = (u32 *)&mdio->msgprot_attrs;
	u32 end_id = base_attr_id + attr_count - 1;
	u32 idx;

	if (end_id >= P64H_MDIO_RPMI_ATTR_MAX_ID)
		return SBI_EBAD_RANGE;

	attr_array += base_attr_id - SBI_MPXY_ATTR_MSGPROTO_ATTR_START;
	for (idx = 0; idx < attr_count; idx++)
		outmem[idx] = cpu_to_le32(attr_array[idx]);

	return SBI_OK;
}

static int p64h_mdio_write_attributes(struct sbi_mpxy_channel *channel,
				      u32 *outmem, u32 base_attr_id,
				      u32 attr_count)
{
	/* All RPMI message protocol attributes are read-only */
	return SBI_EBAD_RANGE;
}

/*
 * Check the message ID and length of a service request, decode it, and
 * return the size of the payload of its response in @payload.
 */
static int p64h_mdio_req_decode(u32 msg_id, const void *msgbuf, u32 msg_len,
				struct p64h_rpmi_mdio_req *req, u32 *payload)
{
	u32 cnt;

	switch (msg_id) {
	case P64H_RPMI_MDIO_SRV_MDC_CFG:
	case P64H_RPMI_MDIO_SRV_WRITE:
	case P64H_RPMI_MDIO_SRV_MMD_WRITE:
	case P64H_RPMI_MDIO_SRV_READ:
	case P64H_RPMI_MDIO_SRV_MMD_READ:
	case P64H_RPMI_MDIO_SRV_MMD_READ_INC:
		break;
	default:
		return SBI_ENOTSUPP;
	}

	if (msg_len < sizeof(*req) || msg_len > P64H_RPMI_MDIO_REQ_PADDED_LEN)
		return SBI_EINVAL;

	/* msgbuf and respbuf share the MPXY shared memory */
	sbi_memcpy(req, msgbuf, sizeof(*req));
	req->id0 = le32_to_cpu(req->id0);
	req->id1 = le32_to_cpu(req->id1);
	req->id2 = le32_to_cpu(req->id2);

	*payload = 0;
	if (msg_id == P64H_RPMI_MDIO_SRV_READ ||
	    msg_id == P64H_RPMI_MDIO_SRV_MMD_READ) {
		*payload = sizeof(u16);
	} else if (msg_id == P64H_RPMI_MDIO_SRV_MMD_READ_INC) {
		cnt = (req->id1 >> 16) & 0xff;
		if (cnt < 1 || cnt > P64H_RPMI_MDIO_READ_INC_MAX)
			return SBI_EINVAL;
		*payload = cnt * sizeof(u16);
	}

	return SBI_OK;
}

/*
 * Write the response {rpmi_rc, p64h_rc} + @payload bytes of @data. The
 * payload is dropped unless both return codes are 0.
 */
static void p64h_mdio_resp_write(void *respbuf, s32 rpmi_rc, u32 p64h_rc,
				 const u16 *data, u32 payload,
				 unsigned long *resp_len)
{
	struct p64h_rpmi_mdio_resp resp;

	if (rpmi_rc || p64h_rc)
		payload = 0;

	resp.rpmi_rc = cpu_to_le32(rpmi_rc);
	resp.p64h_rc = cpu_to_le32(p64h_rc);
	sbi_memcpy(respbuf, &resp, sizeof(resp));
	if (payload)
		sbi_memcpy((u8 *)respbuf + sizeof(resp), data, payload);
	*resp_len = sizeof(resp) + payload;
}

/* GET_RESP: poll the response of the outstanding POST, never waits */
static int p64h_mdio_resp_get(struct p64h_mdio_mpxy *mdio, void *msgbuf,
			      u32 msg_len, void *respbuf, u32 resp_max_len,
			      unsigned long *resp_len)
{
	u16 data[P64H_RPMI_MDIO_READ_INC_MAX];
	struct p64h_rpmi_mdio_req *req;
	u32 svc, payload, p64h_rc;
	u64 deadline;
	s32 rpmi_rc;
	int rc, ret = SBI_OK;

	if (msg_len < sizeof(svc))
		return SBI_EINVAL;

	sbi_memcpy(&svc, msgbuf, sizeof(svc));
	svc = le32_to_cpu(svc);

	spin_lock(&mdio->lock);

	if (!mdio->post.active || svc != mdio->post.svc) {
		if (resp_max_len < sizeof(struct p64h_rpmi_mdio_resp))
			ret = SBI_EINVAL;
		else
			p64h_mdio_resp_write(respbuf, RPMI_ERR_NO_DATA,
					     P64H_RPMI_MDIO_RC_NO_DATA, NULL, 0,
					     resp_len);
		goto out;
	}

	payload = mdio->post_payload;
	if (resp_max_len < sizeof(struct p64h_rpmi_mdio_resp) + payload) {
		ret = SBI_EINVAL;
		goto out;
	}

	deadline = mdio->post.deadline;
	rc = p64h_rpmi_poll(&mdio->post, data, payload, &rpmi_rc, &p64h_rc);

	/*
	 * Transfer error: the System Controller did not execute the
	 * request, so post it again, keeping the deadline of the first
	 * POST. If it cannot be posted, the transfer error is returned.
	 */
	if (!rc && p64h_rpmi_xfer_error(rpmi_rc) &&
	    mdio->post_retries < P64H_RPMI_MDIO_XFER_RETRIES &&
	    sbi_timer_value() <= deadline) {
		req = &mdio->post_req;
		if (!p64h_rpmi_post(P64H_RPMI_SRVGRP_MDIO, mdio->post.svc,
				    req->id0, req->id1, req->id2, NULL, 0,
				    &mdio->post)) {
			mdio->post.deadline = deadline;
			mdio->post_retries++;
			rc = P64H_RPMI_PENDING;
		}
	}

	if (rc == P64H_RPMI_PENDING) {
		p64h_mdio_resp_write(respbuf, RPMI_ERR_BUSY,
				     P64H_RPMI_MDIO_RC_PENDING, NULL, 0,
				     resp_len);
		goto out;
	}

	/* Terminal outcome: the POST is no longer outstanding */
	mdio->post.active = false;
	if (rc)
		ret = rc;
	else
		p64h_mdio_resp_write(respbuf, rpmi_rc, p64h_rc, data, payload,
				     resp_len);

out:
	spin_unlock(&mdio->lock);
	return ret;
}

static int p64h_mdio_send_message_withresp(struct sbi_mpxy_channel *channel,
					   u32 msg_id, void *msgbuf,
					   u32 msg_len, void *respbuf,
					   u32 resp_max_len,
					   unsigned long *resp_len)
{
	struct p64h_mdio_mpxy *mdio =
		container_of(channel, struct p64h_mdio_mpxy, channel);

	if (msg_id == P64H_RPMI_MDIO_MPXY_MSG_RESP_GET)
		return p64h_mdio_resp_get(mdio, msgbuf, msg_len, respbuf,
					  resp_max_len, resp_len);

	/*
	 * No synchronous request: it would wait for the System Controller
	 * with the channel and RPMI locks held. Requests are posted, and
	 * their response polled with GET_RESP.
	 */
	return SBI_ENOTSUPP;
}

static int p64h_mdio_send_message_withoutresp(struct sbi_mpxy_channel *channel,
					      u32 msg_id, void *msgbuf,
					      u32 msg_len)
{
	struct p64h_mdio_mpxy *mdio =
		container_of(channel, struct p64h_mdio_mpxy, channel);
	struct p64h_rpmi_mdio_req req;
	u32 payload;
	int rc;

	rc = p64h_mdio_req_decode(msg_id, msgbuf, msg_len, &req, &payload);
	if (rc)
		return rc;

	spin_lock(&mdio->lock);

	/*
	 * POST: enqueue the request and return. A new POST supersedes an
	 * outstanding one, whose late response is discarded by the next
	 * poll (token mismatch).
	 */
	rc = p64h_rpmi_post(P64H_RPMI_SRVGRP_MDIO, msg_id, req.id0, req.id1,
			    req.id2, NULL, 0, &mdio->post);
	if (!rc) {
		mdio->post_payload = payload;
		mdio->post_req = req;
		mdio->post_retries = 0;
	}

	spin_unlock(&mdio->lock);

	return rc ? SBI_EIO : SBI_OK;
}

static int p64h_mdio_mpxy_init(const void *fdt, int nodeoff,
			       const struct fdt_match *match)
{
	u32 major, minor, patch;
	struct p64h_mdio_mpxy *mdio;
	u64 timeout_us;
	const fdt32_t *val;
	int rc, len;

	/*
	 * The "riscv,sbi-mpxy-channel-id" DT property is mandatory,
	 * as for the mainline MPXY RPMI drivers.
	 */
	val = fdt_getprop(fdt, nodeoff, "riscv,sbi-mpxy-channel-id", &len);
	if (!val || len < (int)sizeof(fdt32_t))
		return SBI_ENODEV;

	/*
	 * MPXY is initialized before sbi_platform_final_init(), so open
	 * the M-mode RPMI channel here. This is a no-op if already open.
	 */
	if (p64h_rpmi_init(fdt))
		return SBI_ENODEV;

	mdio = sbi_zalloc(sizeof(*mdio));
	if (!mdio)
		return SBI_ENOMEM;

	SPIN_LOCK_INIT(mdio->lock);
	mdio->channel.channel_id = fdt32_to_cpu(*val);
	mdio->channel.read_attributes = p64h_mdio_read_attributes;
	mdio->channel.write_attributes = p64h_mdio_write_attributes;
	mdio->channel.send_message_with_response =
					p64h_mdio_send_message_withresp;
	mdio->channel.send_message_without_response =
					p64h_mdio_send_message_withoutresp;

	mdio->channel.attrs.msg_proto_id = SBI_MPXY_MSGPROTO_RPMI_ID;
	mdio->channel.attrs.msg_proto_version = P64H_MDIO_RPMI_VERSION(1, 0);
	mdio->channel.attrs.msg_data_maxlen = P64H_RPMI_MDIO_MSG_MAXLEN;
	/*
	 * A POST never waits to be sent, and its response timeout (ms)
	 * covers the whole request, transfer error retries included. The
	 * MPXY attributes are in microseconds: convert, saturating at the
	 * u32 maximum.
	 */
	timeout_us = (u64)P64H_RPMI_POST_TIMEOUT_MS * 1000;
	if (timeout_us > (u32)-1)
		timeout_us = (u32)-1;
	mdio->channel.attrs.msg_send_timeout = timeout_us;
	mdio->channel.attrs.msg_completion_timeout = timeout_us;

	mdio->msgprot_attrs.servicegrp_id = P64H_RPMI_SRVGRP_MDIO;
	/* Provisional: the System Controller has no per-group version */
	mdio->msgprot_attrs.servicegrp_ver = P64H_MDIO_RPMI_VERSION(1, 0);
	mdio->msgprot_attrs.impl_id = 0;
	/* The platform final init, which reads the version, comes later */
	if (p64h_rpmi_sysc_version(&major, &minor, &patch))
		p64h_rpmi_sysc_version_init();
	if (!p64h_rpmi_sysc_version(&major, &minor, &patch))
		mdio->msgprot_attrs.impl_ver = (major << 16) | (minor & 0xffff);

	rc = sbi_mpxy_register_channel(&mdio->channel);
	if (rc) {
		sbi_free(mdio);
		return rc;
	}

	return SBI_OK;
}

static const struct fdt_match p64h_mdio_match[] = {
	{ .compatible = "microchip,p64h-rpmi-mpxy-mdio" },
	{ },
};

const struct fdt_driver fdt_mpxy_p64h_rpmi_mdio = {
	.match_table = p64h_mdio_match,
	.init = p64h_mdio_mpxy_init,
};
