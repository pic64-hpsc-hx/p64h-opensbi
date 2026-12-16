// SPDX-License-Identifier: BSD-2-Clause
/*
 * Copyright (c) 2026 Microchip Technology Inc.
 *
 * Client of the PIC64-HPSC System Controller (SysC) RPMI services, over
 * the M-mode RPMI shared memory channel of the AppC partition.
 *
 * The SysC sets up the channel: it clears the region, then writes a
 * context header (channel ID, slot and queue sizes, queue layout) in the
 * head slot of the A2P request queue. OpenSBI only reads this header, and
 * uses two queues in polling mode:
 *
 *   A2P_REQ  requests to the SysC     (OpenSBI writes tail, SysC writes head)
 *   P2A_ACK  responses from the SysC  (SysC writes tail, OpenSBI writes head)
 *
 * In each queue, slot 0 holds the head index, slot 1 the tail index, and
 * the messages are in the next slots. The indexes count data slots.
 *
 * This file is only the transport. OpenSBI needs only a few SysC services:
 * they are in p64h_rpmi_services.c, written on top of p64h_rpmi_request(),
 * instead of using the Microchip SysC RPMI library.
 *
 * A request can also be posted (p64h_rpmi_post()) and its response polled
 * later (p64h_rpmi_poll()), so that a caller does not wait in M-mode for
 * the SysC. The lock is held only within one call. The post state is
 * owned by its single caller, which serializes its calls.
 */

#include <libfdt.h>
#include <sbi/riscv_barrier.h>
#include <sbi/riscv_io.h>
#include <sbi/riscv_locks.h>
#include <sbi/sbi_error.h>
#include <sbi/sbi_string.h>
#include <sbi/sbi_timer.h>
#include <sbi_utils/fdt/fdt_helper.h>
#include <sbi_utils/p64h-rpmi/p64h_rpmi.h>

/* M-mode RPMI channel of the AppC partition (rpmi_client_m) */
#define P64H_RPMI_M_COMPATIBLE		"microchip,pic64hpsc-rpmi-m"

/* Context header, at offset 4 of the channel (A2P_REQ head slot) */
#define CTXT_CID			0x04
#define CTXT_A2P_SLOT_SIZE		0x08
#define CTXT_P2A_SLOT_SIZE		0x0c
#define CTXT_A2P_QUEUE_SIZE		0x10
#define CTXT_P2A_QUEUE_SIZE		0x14
#define CTXT_QUEUE(i)			(0x1c + 24 * (i))
#define CTXT_QUEUE_TYPE			0x00
#define CTXT_QUEUE_SIZE			0x04
#define CTXT_QUEUE_BASE			0x08	/* u64, offset in the channel */
#define CTXT_QUEUE_DATA_SLOTS		0x10
#define CTXT_P2A_INT_MODE		0x7c
#define CTXT_A2P_INT_MODE		0x80
#define CTXT_REQ_POSTED			0x88
#define CTXT_END			0x8c

/* Queues, in channel order */
#define QUEUE_A2P_REQ			0
#define QUEUE_P2A_ACK			1
#define QUEUE_P2A_REQ			2
#define QUEUE_A2P_ACK			3
#define QUEUE_COUNT			4
#define QUEUE_RESERVED_SLOTS		2	/* head index, tail index */
#define QUEUE_MIN_SLOTS			4

#define SLOT_SIZE_MIN			64
#define A2P_SLOT_SIZE_ALIGN		0x1000
#define P2A_SLOT_SIZE_ALIGN		0x100

/* Message header */
#define MSG_SERVICEGROUP_ID		0x00	/* u16 */
#define MSG_SERVICE_ID			0x02	/* u8 */
#define MSG_FLAGS			0x03	/* u8 */
#define MSG_DATALEN			0x04	/* u16 */
#define MSG_TOKEN			0x06	/* u16 */
#define MSG_HDR_SIZE			8
#define MSG_FLAGS_TYPE_MASK		0x7
#define MSG_TYPE_REQUEST		0
#define MSG_TYPE_ACK			2

/* Request: header, {id0, id1, id2, pad}, data */
#define REQ_META_SIZE			16
/* Response: header, {rpmi_rc (s32), p64h_rc (u32)}, data */
#define RESP_RPMI_RC			(MSG_HDR_SIZE + 0)
#define RESP_P64H_RC			(MSG_HDR_SIZE + 4)
#define RESP_META_SIZE			8

/* SysC transfer errors (p64h_rpmi_xfer_error()): the request is sent again */
#define RPMI_XFER_RETRIES		50

#define RPMI_POLL_US			100

/* p64h_rpmi_recv_one() results */
#define RECV_EMPTY			0
#define RECV_DROPPED			1
#define RECV_MATCH			2

struct p64h_rpmi_queue {
	void *base;
	u32 slot_size;
	u32 data_slots;
};

struct p64h_rpmi_chan {
	struct p64h_rpmi_queue a2p_req;
	struct p64h_rpmi_queue p2a_ack;
	u16 token;
	bool ready;
};

static struct p64h_rpmi_chan p64h_rpmi;
static spinlock_t p64h_rpmi_lock = SPIN_LOCK_INITIALIZER;


static inline u32 rd32(void *base, unsigned long off)
{
	return readl(base + off);
}

static inline u64 rd64(void *base, unsigned long off)
{
	/* 4-byte aligned only: the header is at offset 4 of the channel */
	return rd32(base, off) | ((u64)rd32(base, off + 4) << 32);
}

static inline void *slot_addr(struct p64h_rpmi_queue *q, u32 idx)
{
	return q->base + (unsigned long)(idx + QUEUE_RESERVED_SLOTS) * q->slot_size;
}

static inline u32 queue_head(struct p64h_rpmi_queue *q)
{
	return readl(q->base);
}

static inline u32 queue_tail(struct p64h_rpmi_queue *q)
{
	return readl(q->base + q->slot_size);
}

static bool slot_size_valid(u32 size, u32 align)
{
	return size >= SLOT_SIZE_MIN && !(size & (align - 1)) &&
	       !(size & (size - 1));
}

/* Check the context header written by the SysC, and set up the queues */
static int p64h_rpmi_setup(void *base, u64 size)
{
	u32 slot[QUEUE_COUNT], qsize[QUEUE_COUNT];
	u32 a2p_slot, p2a_slot, a2p_qsize, p2a_qsize;
	u64 offset = 0, qbase;
	int i, count;

	if (size < CTXT_END)
		return SBI_EINVAL;

	a2p_slot = rd32(base, CTXT_A2P_SLOT_SIZE);
	p2a_slot = rd32(base, CTXT_P2A_SLOT_SIZE);
	a2p_qsize = rd32(base, CTXT_A2P_QUEUE_SIZE);
	p2a_qsize = rd32(base, CTXT_P2A_QUEUE_SIZE);

	/* An all-zero region: the SysC has not set up the channel */
	if (!a2p_slot || !slot_size_valid(a2p_slot, A2P_SLOT_SIZE_ALIGN) ||
	    a2p_slot / 4 < CTXT_END)
		return SBI_ENODEV;
	if (p2a_qsize && !slot_size_valid(p2a_slot, P2A_SLOT_SIZE_ALIGN))
		return SBI_EINVAL;

	/* The A2P channel uses a2p_slot_size, the P2A channel p2a_slot_size */
	slot[QUEUE_A2P_REQ] = slot[QUEUE_P2A_ACK] = a2p_slot;
	qsize[QUEUE_A2P_REQ] = qsize[QUEUE_P2A_ACK] = a2p_qsize;
	slot[QUEUE_P2A_REQ] = slot[QUEUE_A2P_ACK] = p2a_slot;
	qsize[QUEUE_P2A_REQ] = qsize[QUEUE_A2P_ACK] = p2a_qsize;
	count = p2a_qsize ? QUEUE_COUNT : QUEUE_P2A_REQ;

	for (i = 0; i < count; i++) {
		if (qsize[i] % slot[i] || qsize[i] < QUEUE_MIN_SLOTS * slot[i])
			return SBI_EINVAL;

		/* The published layout must be the packed one */
		qbase = rd64(base, CTXT_QUEUE(i) + CTXT_QUEUE_BASE);
		if (rd32(base, CTXT_QUEUE(i) + CTXT_QUEUE_TYPE) != i ||
		    rd32(base, CTXT_QUEUE(i) + CTXT_QUEUE_SIZE) != qsize[i] ||
		    qbase != offset ||
		    rd32(base, CTXT_QUEUE(i) + CTXT_QUEUE_DATA_SLOTS) !=
		    qsize[i] / slot[i] - QUEUE_RESERVED_SLOTS)
			return SBI_EINVAL;
		offset += qsize[i];
	}
	if (offset > size)
		return SBI_EINVAL;

	/* Only polling mode and normal (not posted) requests are supported */
	if (rd32(base, CTXT_A2P_INT_MODE) || rd32(base, CTXT_P2A_INT_MODE) ||
	    readb(base + CTXT_REQ_POSTED))
		return SBI_ENOTSUPP;

	p64h_rpmi.a2p_req.base = base;
	p64h_rpmi.a2p_req.slot_size = a2p_slot;
	p64h_rpmi.a2p_req.data_slots = a2p_qsize / a2p_slot - QUEUE_RESERVED_SLOTS;
	p64h_rpmi.p2a_ack.base = base + a2p_qsize;
	p64h_rpmi.p2a_ack.slot_size = a2p_slot;
	p64h_rpmi.p2a_ack.data_slots = a2p_qsize / a2p_slot - QUEUE_RESERVED_SLOTS;
	p64h_rpmi.ready = true;

	return 0;
}

static int p64h_rpmi_send(u16 grp, u8 svc, const u32 ids[3],
			  const void *data, u32 data_len, u64 timeout)
{
	struct p64h_rpmi_queue *q = &p64h_rpmi.a2p_req;
	u32 head, tail, next;
	void *slot;

	for (;;) {
		head = queue_head(q);
		tail = queue_tail(q);
		if (tail >= q->data_slots || head >= q->data_slots)
			return SBI_EIO;
		next = (tail + 1) % q->data_slots;
		if (next != head)
			break;
		if (sbi_timer_value() > timeout)
			return SBI_ETIMEDOUT;
		sbi_timer_udelay(RPMI_POLL_US);
	}

	slot = slot_addr(q, tail);
	writew(grp, slot + MSG_SERVICEGROUP_ID);
	writeb(svc, slot + MSG_SERVICE_ID);
	writeb(MSG_TYPE_REQUEST, slot + MSG_FLAGS);
	writew(REQ_META_SIZE + data_len, slot + MSG_DATALEN);
	writew(p64h_rpmi.token, slot + MSG_TOKEN);
	writel(ids[0], slot + MSG_HDR_SIZE + 0);
	writel(ids[1], slot + MSG_HDR_SIZE + 4);
	writel(ids[2], slot + MSG_HDR_SIZE + 8);
	writel(0, slot + MSG_HDR_SIZE + 12);
	if (data_len)
		sbi_memcpy(slot + MSG_HDR_SIZE + REQ_META_SIZE, data, data_len);

	/* The message must be visible before the new tail */
	smp_wmb();
	writel(next, q->base + q->slot_size);

	return 0;
}

/*
 * Dequeue one acknowledgment, if any: RECV_MATCH if it is the response of
 * the request {grp, svc, token}, RECV_DROPPED if it is the acknowledgment
 * of another (older) request, RECV_EMPTY if the queue is empty.
 */
static int p64h_rpmi_recv_one(u16 grp, u8 svc, u16 req_token, s32 *rpmi_rc,
			      u32 *p64h_rc, void *data, u32 data_len)
{
	struct p64h_rpmi_queue *q = &p64h_rpmi.p2a_ack;
	u32 head, tail, len;
	u16 token;
	void *slot;
	bool match;

	head = queue_head(q);
	tail = queue_tail(q);
	if (tail >= q->data_slots || head >= q->data_slots)
		return SBI_EIO;
	if (head == tail)
		return RECV_EMPTY;

	/* Read the message only after the tail */
	smp_rmb();
	slot = slot_addr(q, head);
	len = readw(slot + MSG_DATALEN);
	token = readw(slot + MSG_TOKEN);
	*rpmi_rc = (s32)readl(slot + RESP_RPMI_RC);
	*p64h_rc = readl(slot + RESP_P64H_RC);

	match = (readb(slot + MSG_FLAGS) & MSG_FLAGS_TYPE_MASK) ==
		MSG_TYPE_ACK && len >= RESP_META_SIZE;
	if (match && p64h_rpmi_xfer_error(*rpmi_rc)) {
		/*
		 * Transfer error: the group and service may be wrong. The
		 * SysC sends token 0 when the header of the request was
		 * corrupt (UART transport only), otherwise the token of the
		 * request.
		 */
		match = !token || token == req_token;
	} else {
		match = match &&
			readw(slot + MSG_SERVICEGROUP_ID) == grp &&
			readb(slot + MSG_SERVICE_ID) == svc &&
			(!token || token == req_token);
		if (match && !*rpmi_rc && !*p64h_rc) {
			if (len != RESP_META_SIZE + data_len)
				*rpmi_rc = -1;
			else if (data_len)
				sbi_memcpy(data, slot + MSG_HDR_SIZE +
					   RESP_META_SIZE, data_len);
		}
	}

	/* Release the slot */
	smp_mb();
	writel((head + 1) % q->data_slots, q->base);

	return match ? RECV_MATCH : RECV_DROPPED;
}

/*
 * Wait for the response of the request in flight. Acknowledgments of
 * older requests (for example after a timeout, or of an outstanding post)
 * are dropped.
 */
static int p64h_rpmi_recv(u16 grp, u8 svc, s32 *rpmi_rc, u32 *p64h_rc,
			  void *data, u32 data_len, u64 timeout)
{
	int rc;

	for (;;) {
		rc = p64h_rpmi_recv_one(grp, svc, p64h_rpmi.token, rpmi_rc,
					p64h_rc, data, data_len);
		if (rc < 0)
			return rc;
		if (rc == RECV_MATCH)
			return 0;
		if (rc == RECV_EMPTY) {
			if (sbi_timer_value() > timeout)
				return SBI_ETIMEDOUT;
			sbi_timer_udelay(RPMI_POLL_US);
		}
	}
}

/* Next request token, under the lock. Token 0 is reserved. */
static void p64h_rpmi_next_token(void)
{
	if (!++p64h_rpmi.token)
		p64h_rpmi.token = 1;
}

int p64h_rpmi_request_rc(u16 grp, u8 svc, u32 id0, u32 id1, u32 id2,
			 const void *req, u32 req_len, void *resp, u32 resp_len,
			 s32 *rpmi_rc, u32 *p64h_rc)
{
	u32 ids[3] = { id0, id1, id2 };
	struct p64h_rpmi_queue *q = &p64h_rpmi.a2p_req;
	u64 timeout;
	int rc, try;

	if (!p64h_rpmi.ready)
		return SBI_ENODEV;
	if (MSG_HDR_SIZE + REQ_META_SIZE + req_len > q->slot_size ||
	    MSG_HDR_SIZE + RESP_META_SIZE + resp_len > q->slot_size)
		return SBI_EINVAL;

	*rpmi_rc = 0;
	*p64h_rc = 0;

	spin_lock(&p64h_rpmi_lock);

	p64h_rpmi_next_token();

	/* One deadline for the whole request, retries included */
	timeout = sbi_timer_value_after_msecs(P64H_RPMI_TIMEOUT_MS);
	for (try = 0; try <= RPMI_XFER_RETRIES; try++) {
		rc = p64h_rpmi_send(grp, svc, ids, req, req_len, timeout);
		if (rc)
			break;

		rc = p64h_rpmi_recv(grp, svc, rpmi_rc, p64h_rc, resp,
				    resp_len, timeout);
		if (rc)
			break;

		if (!p64h_rpmi_xfer_error(*rpmi_rc))
			break;
	}

	spin_unlock(&p64h_rpmi_lock);

	return rc;
}

int p64h_rpmi_request(u16 grp, u8 svc, u32 id0, u32 id1, u32 id2,
		      const void *req, u32 req_len, void *resp, u32 resp_len)
{
	u32 p64h_rc;
	s32 rpmi_rc;
	int rc;

	rc = p64h_rpmi_request_rc(grp, svc, id0, id1, id2, req, req_len,
				  resp, resp_len, &rpmi_rc, &p64h_rc);
	if (rc)
		return rc;
	if (rpmi_rc || p64h_rc)
		return SBI_EFAIL;

	return 0;
}

int p64h_rpmi_post(u16 grp, u8 svc, u32 id0, u32 id1, u32 id2,
		   const void *req, u32 req_len, struct p64h_rpmi_post *post)
{
	u32 ids[3] = { id0, id1, id2 };
	struct p64h_rpmi_queue *q = &p64h_rpmi.a2p_req;
	int rc;

	post->active = false;
	if (!p64h_rpmi.ready)
		return SBI_ENODEV;
	if (MSG_HDR_SIZE + REQ_META_SIZE + req_len > q->slot_size)
		return SBI_EINVAL;

	spin_lock(&p64h_rpmi_lock);

	p64h_rpmi_next_token();

	/* One attempt: a timeout in the past does not wait for a free slot */
	rc = p64h_rpmi_send(grp, svc, ids, req, req_len, 0);
	if (rc == SBI_ETIMEDOUT)
		rc = SBI_ENOSPC;
	if (!rc) {
		post->deadline =
			sbi_timer_value_after_msecs(P64H_RPMI_POST_TIMEOUT_MS);
		post->grp = grp;
		post->token = p64h_rpmi.token;
		post->svc = svc;
		post->active = true;
	}

	spin_unlock(&p64h_rpmi_lock);

	return rc;
}

int p64h_rpmi_poll(struct p64h_rpmi_post *post, void *resp, u32 resp_len,
		   s32 *rpmi_rc, u32 *p64h_rc)
{
	struct p64h_rpmi_queue *q = &p64h_rpmi.p2a_ack;
	int rc = RECV_EMPTY;
	u32 i;

	if (!post->active)
		return SBI_EINVALID_STATE;
	if (!p64h_rpmi.ready)
		return SBI_ENODEV;
	if (MSG_HDR_SIZE + RESP_META_SIZE + resp_len > q->slot_size)
		return SBI_EINVAL;

	*rpmi_rc = 0;
	*p64h_rc = 0;

	spin_lock(&p64h_rpmi_lock);

	/* Drain the acknowledgments already queued, at most one queue */
	for (i = 0; i < q->data_slots; i++) {
		rc = p64h_rpmi_recv_one(post->grp, post->svc, post->token,
					rpmi_rc, p64h_rc, resp, resp_len);
		if (rc != RECV_DROPPED)
			break;
	}

	spin_unlock(&p64h_rpmi_lock);

	if (rc == RECV_MATCH) {
		rc = 0;
	} else if (rc >= 0) {
		*rpmi_rc = 0;
		*p64h_rc = 0;
		if (sbi_timer_value() <= post->deadline)
			return P64H_RPMI_PENDING;
		rc = SBI_ETIMEDOUT;
	}
	post->active = false;

	return rc;
}

int p64h_rpmi_init(const void *fdt)
{
	u64 addr, size;
	int nodeoff, rc;

	if (p64h_rpmi.ready)
		return 0;
	if (!fdt)
		return SBI_EINVAL;

	nodeoff = fdt_node_offset_by_compatible(fdt, -1, P64H_RPMI_M_COMPATIBLE);
	if (nodeoff < 0)
		return SBI_ENODEV;

	rc = fdt_get_node_addr_size(fdt, nodeoff, 0, &addr, &size);
	if (rc)
		return rc;

	return p64h_rpmi_setup((void *)(unsigned long)addr, size);
}
