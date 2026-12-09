/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Microchip Technology Inc.
 *
 * Microchip SBI vendor extension (EID 0x09000029): IPC function group.
 * The layout of every structure below is ABI: it must stay identical to
 * the one used by the Linux driver drivers/mailbox/mailbox-mchp-ipc-sbi.c.
 *
 * PIC64-HPSC SBI extension (EID 0x08503634): boot status function group.
 * The experimental EID space has no allocation rules; the low 24 bits
 * spell "P64" in ASCII.
 */

#ifndef __MICROCHIP_P64H_SBI_H__
#define __MICROCHIP_P64H_SBI_H__

#include <sbi/sbi_ecall_interface.h>
#include <sbi/sbi_types.h>

#define MICROCHIP_VENDOR_ID		0x29
#define SBI_EXT_MICROCHIP		(SBI_EXT_VENDOR_START | MICROCHIP_VENDOR_ID)

/* IPC function IDs */
#define SBI_EXT_IPC_PROBE		0x100	/* a0: struct mchp_ipc_probe * */
#define SBI_EXT_IPC_CH_INIT		0x101	/* a0: chan-id, a1: struct mchp_ipc_init * */
#define SBI_EXT_IPC_SEND		0x102	/* a0: chan-id, a1: struct mchp_ipc_sbi_msg * */
#define SBI_EXT_IPC_RECEIVE		0x103	/* a0: chan-id, a1: struct mchp_ipc_sbi_rx_msg * */
#define SBI_EXT_IPC_STATUS		0x104	/* a0: chan-id, a1: struct mchp_ipc_status * */

#define SBI_EXT_P64H			(SBI_EXT_EXPERIMENTAL_START | 0x503634)

/* PIC64-HPSC function IDs */
#define SBI_EXT_P64H_BOOT_STATUS_SET	0x0	/* a0: enum p64h_boot_stat_stage */

/* Value of mchp_ipc_probe.hw_type */
enum mchp_ipc_hw {
	MIV_IHC,
	P64H_IPC,
	IPC_HW_NONE,
};

/* Events reported in mchp_ipc_sbi_rx_msg.irq_type */
#define IPC_OPS_NOT_SUPPORTED		BIT(0)
#define IPC_MP_IRQ			BIT(1)	/* Message present */
#define IPC_MC_IRQ			BIT(2)	/* Message cleared */

struct mchp_ipc_probe {
	enum mchp_ipc_hw hw_type;	/* out */
	u8 num_channels;		/* out */
};

struct mchp_ipc_init {
	u16 max_msg_size;		/* out: in bytes */
};

struct mchp_ipc_status {
	u32 status;			/* out: bit 0 MP, bit 1 MC */
	u8 cluster;
};

struct mchp_ipc_sbi_msg {
	u64 buf_addr;			/* in: physical address of the data */
	u16 size;			/* in: data size (RECEIVE: out too) */
	u8 irq_type;			/* unused */
};

struct mchp_ipc_sbi_rx_msg {
	struct mchp_ipc_sbi_msg msg;
	u8 irq_type;			/* out: IPC_MP_IRQ | IPC_MC_IRQ */
};

_Static_assert(sizeof(struct mchp_ipc_probe) == 8, "SBI ABI");
_Static_assert(sizeof(struct mchp_ipc_init) == 2, "SBI ABI");
_Static_assert(sizeof(struct mchp_ipc_status) == 8, "SBI ABI");
_Static_assert(sizeof(struct mchp_ipc_sbi_msg) == 16, "SBI ABI");
_Static_assert(__builtin_offsetof(struct mchp_ipc_sbi_msg, size) == 8,
	       "SBI ABI");
_Static_assert(sizeof(struct mchp_ipc_sbi_rx_msg) == 24, "SBI ABI");
_Static_assert(__builtin_offsetof(struct mchp_ipc_sbi_rx_msg, irq_type) == 16,
	       "SBI ABI");

int p64h_sbi_register(void);

#endif
