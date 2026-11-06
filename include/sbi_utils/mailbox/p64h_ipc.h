/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Microchip Technology Inc.
 */

#ifndef __MAILBOX_P64H_IPC_H__
#define __MAILBOX_P64H_IPC_H__

#include <sbi/sbi_types.h>
#include <sbi_utils/mailbox/fdt_mailbox.h>

/** Maximum message size of a channel, in bytes (16 x 32-bit words) */
#define P64H_IPC_MSG_SIZE_MAX		64

/** Pending event bits returned by p64h_ipc_irq_get_clear() */
#define P64H_IPC_IRQ_MP			BIT(0)	/* Message present */
#define P64H_IPC_IRQ_MC			BIT(16)	/* Message cleared */

struct p64h_ipc_chan;

/** FDT mailbox driver for "microchip,p64h-ipc" channel nodes */
extern struct fdt_mailbox fdt_mailbox_p64h_ipc;

/** Number of IPC channels probed so far */
u32 p64h_ipc_num_channels(void);

/** Find a probed IPC channel by its "chan-id", or NULL */
struct p64h_ipc_chan *p64h_ipc_chan_find(u32 chan_id);

/** Enable the channel in both directions and its MP/MC interrupts */
void p64h_ipc_chan_enable(struct p64h_ipc_chan *chan);

/** Send a message; SBI_EINVALID_STATE if the channel is not idle */
int p64h_ipc_send(struct p64h_ipc_chan *chan, const void *buf, u32 len);

/** Read and clear (write-1-to-clear) the pending MP/MC events */
u32 p64h_ipc_irq_get_clear(struct p64h_ipc_chan *chan);

/** Live (unlatched) MP/MC interrupt state */
u32 p64h_ipc_irq_status(struct p64h_ipc_chan *chan);

/** Size in bytes of the received message, 0 if none */
u32 p64h_ipc_msg_size(struct p64h_ipc_chan *chan);

/** Copy up to len bytes of the received message; returns bytes copied */
u32 p64h_ipc_msg_read(struct p64h_ipc_chan *chan, void *buf, u32 len);

/** Release the received message and notify the sender (MC event) */
void p64h_ipc_msg_clear(struct p64h_ipc_chan *chan);

/** Acknowledge a message cleared event */
void p64h_ipc_clear_ack(struct p64h_ipc_chan *chan);

#endif
