/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Microchip Technology Inc.
 *
 * Microchip PIC64-HPSC Inter-Processor Communication (IPC) channel driver.
 * Each "microchip,p64h-ipc" DT node describes one channel, with its own
 * register region, and is registered as a single-channel mailbox
 * controller.
 */

#include <libfdt.h>
#include <sbi/riscv_io.h>
#include <sbi/sbi_error.h>
#include <sbi/sbi_heap.h>
#include <sbi/sbi_list.h>
#include <sbi/sbi_string.h>
#include <sbi_utils/fdt/fdt_helper.h>
#include <sbi_utils/mailbox/p64h_ipc.h>

/* clang-format off */

#define IPC_CHANNEL_CFG			0x000
#define IPC_CHANNEL_CFG_TX_EN		BIT(0)
#define IPC_CHANNEL_CFG_RX_EN		BIT(1)

#define IPC_CHANNEL_STAT		0x004
#define IPC_CHANNEL_STAT_TX_STATE	(0x3 << 4)
#define IPC_CHANNEL_STAT_RX_STATE	(0x3 << 6)

#define IPC_CHANNEL_INTR_I		0x008	/* Latched, write 1 to clear */
#define IPC_CHANNEL_INTR_IE		0x00c
#define IPC_CHANNEL_INTR_IV		0x010	/* Live value */

#define IPC_CHANNEL_CONTROL		0x014
#define IPC_CONTROL_REMOTE_MSG_PRESENT	BIT(0)
#define IPC_CONTROL_REMOTE_MSG_CLEARED	BIT(1)
#define IPC_CONTROL_MSG_CLEARED_ACK	BIT(2)

#define IPC_MSG_SIZE			0x018	/* [31:16] sent, [15:0] received */
#define IPC_MSG_SIZE_RX_MASK		0xffff
#define IPC_MSG_SIZE_TX_SHIFT		16

#define IPC_MSG_IN(n)			(0x100 + (n) * 4)
#define IPC_MSG_OUT(n)			(0x200 + (n) * 4)

/* clang-format on */

struct p64h_ipc_chan {
	struct mbox_controller controller;
	struct mbox_chan chan;
	struct sbi_dlist node;
	unsigned long base;
	u32 chan_id;
};

static SBI_LIST_HEAD(p64h_ipc_list);
static u32 p64h_ipc_count;

static u32 ipc_read(struct p64h_ipc_chan *ipc, u32 off)
{
	return readl((void *)(ipc->base + off));
}

static void ipc_write(struct p64h_ipc_chan *ipc, u32 off, u32 val)
{
	writel(val, (void *)(ipc->base + off));
}

u32 p64h_ipc_num_channels(void)
{
	return p64h_ipc_count;
}

struct p64h_ipc_chan *p64h_ipc_chan_find(u32 chan_id)
{
	struct p64h_ipc_chan *ipc;

	sbi_list_for_each_entry(ipc, &p64h_ipc_list, node) {
		if (ipc->chan_id == chan_id)
			return ipc;
	}

	return NULL;
}

void p64h_ipc_chan_enable(struct p64h_ipc_chan *ipc)
{
	ipc_write(ipc, IPC_CHANNEL_CFG,
		  IPC_CHANNEL_CFG_TX_EN | IPC_CHANNEL_CFG_RX_EN);
	ipc_write(ipc, IPC_CHANNEL_INTR_IE, P64H_IPC_IRQ_MP | P64H_IPC_IRQ_MC);
}

int p64h_ipc_send(struct p64h_ipc_chan *ipc, const void *buf, u32 len)
{
	const u8 *src = buf;
	u32 i, word;

	if (!len || len > P64H_IPC_MSG_SIZE_MAX)
		return SBI_EINVAL;

	if (ipc_read(ipc, IPC_CHANNEL_STAT) &
	    (IPC_CHANNEL_STAT_TX_STATE | IPC_CHANNEL_STAT_RX_STATE))
		return SBI_EINVALID_STATE;

	for (i = 0; i < len; i += sizeof(word)) {
		word = 0;
		sbi_memcpy(&word, &src[i],
			   (len - i) < sizeof(word) ? (len - i) : sizeof(word));
		ipc_write(ipc, IPC_MSG_IN(i / sizeof(word)), word);
	}

	ipc_write(ipc, IPC_MSG_SIZE, len << IPC_MSG_SIZE_TX_SHIFT);
	ipc_write(ipc, IPC_CHANNEL_CONTROL,
		  ipc_read(ipc, IPC_CHANNEL_CONTROL) |
		  IPC_CONTROL_REMOTE_MSG_PRESENT);

	return 0;
}

u32 p64h_ipc_irq_get_clear(struct p64h_ipc_chan *ipc)
{
	u32 pending = ipc_read(ipc, IPC_CHANNEL_INTR_I);

	ipc_write(ipc, IPC_CHANNEL_INTR_I, pending);

	return pending;
}

u32 p64h_ipc_irq_status(struct p64h_ipc_chan *ipc)
{
	return ipc_read(ipc, IPC_CHANNEL_INTR_IV);
}

u32 p64h_ipc_msg_size(struct p64h_ipc_chan *ipc)
{
	return ipc_read(ipc, IPC_MSG_SIZE) & IPC_MSG_SIZE_RX_MASK;
}

u32 p64h_ipc_msg_read(struct p64h_ipc_chan *ipc, void *buf, u32 len)
{
	u32 i, word, size = p64h_ipc_msg_size(ipc);
	u8 *dst = buf;

	if (len > size)
		len = size;
	if (len > P64H_IPC_MSG_SIZE_MAX)
		len = P64H_IPC_MSG_SIZE_MAX;

	for (i = 0; i < len; i += sizeof(word)) {
		word = ipc_read(ipc, IPC_MSG_OUT(i / sizeof(word)));
		sbi_memcpy(&dst[i], &word,
			   (len - i) < sizeof(word) ? (len - i) : sizeof(word));
	}

	return len;
}

void p64h_ipc_msg_clear(struct p64h_ipc_chan *ipc)
{
	if (!p64h_ipc_msg_size(ipc))
		return;

	ipc_write(ipc, IPC_MSG_SIZE, 0);
	ipc_write(ipc, IPC_CHANNEL_CONTROL, IPC_CONTROL_REMOTE_MSG_CLEARED);
}

void p64h_ipc_clear_ack(struct p64h_ipc_chan *ipc)
{
	ipc_write(ipc, IPC_CHANNEL_CONTROL, IPC_CONTROL_MSG_CLEARED_ACK);
}

static struct mbox_chan *p64h_ipc_request_chan(struct mbox_controller *mbox,
					       u32 *chan_args)
{
	struct p64h_ipc_chan *ipc =
		container_of(mbox, struct p64h_ipc_chan, controller);

	/* A node serves the single channel named by its own "chan-id" */
	if (chan_args[0] != ipc->chan_id)
		return NULL;

	return &ipc->chan;
}

static int p64h_ipc_xfer(struct mbox_chan *chan, struct mbox_xfer *xfer)
{
	struct p64h_ipc_chan *ipc =
		container_of(chan->mbox, struct p64h_ipc_chan, controller);
	int rc;

	if (xfer->tx) {
		rc = p64h_ipc_send(ipc, xfer->tx, xfer->tx_len);
		if (rc)
			return rc;
	}

	if (xfer->rx) {
		if (!p64h_ipc_msg_size(ipc))
			return SBI_ENOENT;
		xfer->rx_len = p64h_ipc_msg_read(ipc, xfer->rx, xfer->rx_len);
		p64h_ipc_msg_clear(ipc);
	}

	return 0;
}

static int p64h_ipc_init(const void *fdt, int nodeoff,
			 const struct fdt_match *match)
{
	struct p64h_ipc_chan *ipc;
	const fdt32_t *val;
	u64 addr, size;
	int len, rc;

	rc = fdt_get_node_addr_size(fdt, nodeoff, 0, &addr, &size);
	if (rc)
		return rc;
	if (size < IPC_MSG_OUT(P64H_IPC_MSG_SIZE_MAX / sizeof(u32)))
		return SBI_EINVAL;

	val = fdt_getprop(fdt, nodeoff, "chan-id", &len);
	if (!val || len < (int)sizeof(*val))
		return SBI_EINVAL;

	ipc = sbi_zalloc(sizeof(*ipc));
	if (!ipc)
		return SBI_ENOMEM;

	ipc->base = (unsigned long)addr;
	ipc->chan_id = fdt32_to_cpu(*val);

	ipc->controller.id = nodeoff;
	ipc->controller.max_xfer_len = P64H_IPC_MSG_SIZE_MAX;
	ipc->controller.driver = &fdt_mailbox_p64h_ipc;
	ipc->controller.request_chan = p64h_ipc_request_chan;
	ipc->controller.xfer = p64h_ipc_xfer;

	rc = mbox_controller_add(&ipc->controller);
	if (rc) {
		sbi_free(ipc);
		return rc;
	}

	sbi_list_add_tail(&ipc->node, &p64h_ipc_list);
	p64h_ipc_count++;

	return 0;
}

static const struct fdt_match p64h_ipc_match[] = {
	{ .compatible = "microchip,p64h-ipc" },
	{ },
};

struct fdt_mailbox fdt_mailbox_p64h_ipc = {
	.driver = {
		.match_table = p64h_ipc_match,
		.init = p64h_ipc_init,
	},
	.xlate = fdt_mailbox_simple_xlate,
};
