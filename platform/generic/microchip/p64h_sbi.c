/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Microchip Technology Inc.
 *
 * Microchip SBI vendor extension: IPC function group, used by the Linux
 * driver drivers/mailbox/mailbox-mchp-ipc-sbi.c to exchange messages with
 * the System Controller through the PIC64-HPSC IPC channels.
 *
 * PIC64-HPSC SBI extension: boot status function group, used to report
 * the AppC boot stages.
 */

#include <sbi/riscv_asm.h>
#include <sbi/riscv_encoding.h>
#include <sbi/sbi_domain.h>
#include <sbi/sbi_ecall.h>
#include <sbi/sbi_error.h>
#include <sbi/sbi_hart_protection.h>
#include <sbi/sbi_string.h>
#include <sbi/sbi_trap.h>
#include <sbi_utils/mailbox/p64h_ipc.h>
#include <microchip/p64h_boot_stat.h>
#include <microchip/p64h_sbi.h>

#ifdef CONFIG_MICROCHIP_P64H_IPC_SBI
/*
 * Every pointer passed by the caller must lie in memory its domain can
 * access with the requested permissions, from the mode it called from;
 * otherwise SBI_ERR_INVALID_ADDRESS is returned. The data is copied
 * through a local buffer, with the range mapped for M-mode only while it
 * is accessed. Other errors are reported as SBI_ERR_FAILED.
 */
static bool p64h_sbi_addr_ok(unsigned long addr, unsigned long size,
			     unsigned long flags)
{
	unsigned long mode = (csr_read(CSR_MSTATUS) & MSTATUS_MPP) >>
			     MSTATUS_MPP_SHIFT;

	if (!size || addr + size < addr)
		return false;

	return sbi_domain_check_addr_range(sbi_domain_thishart_ptr(),
					   addr, size, mode, flags);
}

static int p64h_sbi_copy_from(void *dst, u64 src, unsigned long size)
{
	/* On RV32, M-mode cannot address above 4 GiB */
	if (src != (unsigned long)src ||
	    !p64h_sbi_addr_ok(src, size, SBI_DOMAIN_READ))
		return SBI_ERR_INVALID_ADDRESS;

	sbi_hart_protection_map_range(src, size);
	sbi_memcpy(dst, (void *)(unsigned long)src, size);
	sbi_hart_protection_unmap_range(src, size);

	return 0;
}

static int p64h_sbi_copy_to(u64 dst, const void *src, unsigned long size)
{
	if (dst != (unsigned long)dst ||
	    !p64h_sbi_addr_ok(dst, size, SBI_DOMAIN_WRITE))
		return SBI_ERR_INVALID_ADDRESS;

	sbi_hart_protection_map_range(dst, size);
	sbi_memcpy((void *)(unsigned long)dst, src, size);
	sbi_hart_protection_unmap_range(dst, size);

	return 0;
}

static int p64h_sbi_ipc_probe(unsigned long addr)
{
	struct mchp_ipc_probe probe = {
		.hw_type = P64H_IPC,
		.num_channels = p64h_ipc_num_channels(),
	};

	return p64h_sbi_copy_to(addr, &probe, sizeof(probe));
}

static int p64h_sbi_ipc_ch_init(struct p64h_ipc_chan *chan,
				unsigned long addr)
{
	struct mchp_ipc_init init = { .max_msg_size = P64H_IPC_MSG_SIZE_MAX };
	int rc;

	rc = p64h_sbi_copy_to(addr, &init, sizeof(init));
	if (rc)
		return rc;

	p64h_ipc_chan_enable(chan);

	return 0;
}

static int p64h_sbi_ipc_send(struct p64h_ipc_chan *chan, unsigned long addr)
{
	u8 data[P64H_IPC_MSG_SIZE_MAX];
	struct mchp_ipc_sbi_msg msg;
	int rc;

	rc = p64h_sbi_copy_from(&msg, addr, sizeof(msg));
	if (rc)
		return rc;
	if (!msg.size || msg.size > P64H_IPC_MSG_SIZE_MAX)
		return SBI_ERR_FAILED;

	rc = p64h_sbi_copy_from(data, msg.buf_addr, msg.size);
	if (rc)
		return rc;

	return p64h_ipc_send(chan, data, msg.size) ? SBI_ERR_FAILED : 0;
}

static int p64h_sbi_ipc_receive(struct p64h_ipc_chan *chan,
				unsigned long addr)
{
	u8 data[P64H_IPC_MSG_SIZE_MAX];
	struct mchp_ipc_sbi_rx_msg rx;
	u32 pending, len;
	int rc;

	rc = p64h_sbi_copy_from(&rx.msg, addr, sizeof(rx.msg));
	if (rc)
		return rc;
	if (rx.msg.size > P64H_IPC_MSG_SIZE_MAX)
		return SBI_ERR_FAILED;
	/* The whole structure, event mask included, is written back */
	if (!p64h_sbi_addr_ok(addr, sizeof(rx), SBI_DOMAIN_WRITE))
		return SBI_ERR_INVALID_ADDRESS;

	rx.irq_type = 0;

	/*
	 * Latch and clear the pending events in one shot, before draining
	 * the message: INTR_I is edge latched and write-1-to-clear, so an
	 * event arriving meanwhile re-latches and is reported on the next
	 * call instead of being lost.
	 */
	pending = p64h_ipc_irq_get_clear(chan);

	if (pending & P64H_IPC_IRQ_MP) {
		rx.irq_type |= IPC_MP_IRQ;
		len = p64h_ipc_msg_size(chan);
		/* Never write past the buffer announced by the caller */
		if (len > rx.msg.size)
			len = rx.msg.size;
		len = p64h_ipc_msg_read(chan, data, len);
		if (len) {
			rc = p64h_sbi_copy_to(rx.msg.buf_addr, data, len);
			if (rc)
				return rc;
		}
		rx.msg.size = len;
		p64h_ipc_msg_clear(chan);
	}

	if (pending & P64H_IPC_IRQ_MC) {
		rx.irq_type |= IPC_MC_IRQ;
		p64h_ipc_clear_ack(chan);
	}

	return p64h_sbi_copy_to(addr, &rx, sizeof(rx));
}

static int p64h_sbi_ipc_status(struct p64h_ipc_chan *chan,
			       unsigned long addr)
{
	struct mchp_ipc_status status;
	u32 live;
	int rc;

	rc = p64h_sbi_copy_from(&status, addr, sizeof(status));
	if (rc)
		return rc;

	live = p64h_ipc_irq_status(chan);
	status.status = ((live & P64H_IPC_IRQ_MP) ? BIT(0) : 0) |
			((live & P64H_IPC_IRQ_MC) ? BIT(1) : 0);

	return p64h_sbi_copy_to(addr, &status, sizeof(status));
}

static int p64h_sbi_ipc_handler(unsigned long funcid,
				struct sbi_trap_regs *regs)
{
	struct p64h_ipc_chan *chan;

	if (funcid == SBI_EXT_IPC_PROBE)
		return p64h_sbi_ipc_probe(regs->a0);

	if (funcid < SBI_EXT_IPC_CH_INIT || funcid > SBI_EXT_IPC_STATUS)
		return SBI_ERR_NOT_SUPPORTED;

	chan = p64h_ipc_chan_find(regs->a0);
	if (!chan)
		return SBI_ERR_FAILED;

	switch (funcid) {
	case SBI_EXT_IPC_CH_INIT:
		return p64h_sbi_ipc_ch_init(chan, regs->a1);
	case SBI_EXT_IPC_SEND:
		return p64h_sbi_ipc_send(chan, regs->a1);
	case SBI_EXT_IPC_RECEIVE:
		return p64h_sbi_ipc_receive(chan, regs->a1);
	default:
		return p64h_sbi_ipc_status(chan, regs->a1);
	}
}

static bool p64h_sbi_ipc_available(void)
{
	return p64h_ipc_num_channels() != 0;
}
#else
static int p64h_sbi_ipc_handler(unsigned long funcid,
				struct sbi_trap_regs *regs)
{
	return SBI_ERR_NOT_SUPPORTED;
}

static bool p64h_sbi_ipc_available(void)
{
	return false;
}
#endif

static int p64h_sbi_mchp_handler(unsigned long extid, unsigned long funcid,
				 struct sbi_trap_regs *regs,
				 struct sbi_ecall_return *out)
{
	return p64h_sbi_ipc_handler(funcid, regs);
}

static struct sbi_ecall_extension p64h_sbi_mchp_ext = {
	.name		= "mchp",
	.extid_start	= SBI_EXT_MICROCHIP,
	.extid_end	= SBI_EXT_MICROCHIP,
	.handle		= p64h_sbi_mchp_handler,
};

static int p64h_sbi_p64h_handler(unsigned long extid, unsigned long funcid,
				 struct sbi_trap_regs *regs,
				 struct sbi_ecall_return *out)
{
	if (funcid != SBI_EXT_P64H_BOOT_STATUS_SET)
		return SBI_ERR_NOT_SUPPORTED;

	return p64h_boot_stat_set_stage(regs->a0);
}

static struct sbi_ecall_extension p64h_sbi_p64h_ext = {
	.name		= "p64h",
	.extid_start	= SBI_EXT_P64H,
	.extid_end	= SBI_EXT_P64H,
	.handle		= p64h_sbi_p64h_handler,
};

int p64h_sbi_register(void)
{
	int rc;

	if (p64h_sbi_ipc_available()) {
		rc = sbi_ecall_register_extension(&p64h_sbi_mchp_ext);
		if (rc)
			return rc;
	}

	if (p64h_boot_stat_enabled())
		return sbi_ecall_register_extension(&p64h_sbi_p64h_ext);

	return 0;
}
