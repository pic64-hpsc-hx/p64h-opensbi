Microchip PIC64-HPSC Platform
=============================

The Microchip PIC64-HPSC is a RISC-V SoC with up to 8 application cores
(SiFive X288, RV64GCVH) in two quad-core clusters, with RISC-V AIA
(APLIC, IMSIC), dual-core lockstep (DCLS) support and a System
Controller that boots the application cores and owns the platform
resources.

The platform support uses the *Generic* platform. It is selected by the
root DT compatible "microchip,p64h-dev".

To build the platform-specific library and firmware images, provide the
*PLATFORM=generic* parameter to the top level `make` command.

Platform Options
----------------

* **CONFIG_PLATFORM_MICROCHIP_P64H**: the platform override.
* **CONFIG_MICROCHIP_P64H_IPC_SBI**: the IPC SBI vendor extension
  described below, enabled by default with the platform. It selects
  **CONFIG_FDT_MAILBOX_P64H_IPC**, the driver of the IPC channels.
* **CONFIG_P64H_RPMI**: the client of the SysC RPMI services, described
  below.

Building Microchip PIC64-HPSC Platform
--------------------------------------

The application cores start OpenSBI from DDR at 0x4000000000:

```
make PLATFORM=generic FW_TEXT_START=0x4000000000
```

The boot loader of the System Controller loads the firmware and starts
it with the *fw_dynamic* interface (see [fw_dynamic.md]).

Platform Behavior
-----------------

* **Cold boot hart**: Linux makes the cold boot hart its boot CPU, and
  only the boot CPU riscv,cpu-intc gets an IRQ domain. The tile-local
  interrupts of the DT target the first enabled core, so only the first
  enabled hart under /cpus is allowed to do the cold boot. A
  "cold-boot-harts" property in /chosen/opensbi-config takes precedence.
* **Tile-local interrupts**: the timers and watchdogs can raise local
  interrupts on the riscv,cpu-intc of a core: LEIP0-7 (bits 24-31) and
  LEIP8-23 (bits 48-63). They are delegated to S-mode on every hart.

DT Nodes
--------

Root node:

```
	compatible = "microchip,p64h-dev";
```

IPC channel node (one per channel):

```
	ipc_0_chan_0: ipc_0_chan_0@40019000000 {
		compatible = "microchip,p64h-ipc";
		reg = <0x400 0x19000000 0x0 0x1000>;
		chan-id = <0>;
		#mbox-cells = <1>;
	};
```

IPC SBI Extension
-----------------

The Microchip SBI vendor extension (EID **0x09000029**) gives S-mode
software access to the IPC channels. It is registered only when the DT
describes at least one "microchip,p64h-ipc" node. It is used by the
Linux driver drivers/mailbox/mailbox-mchp-ipc-sbi.c.

| FID   | Name     | a0          | a1                            |
|-------|----------|-------------|-------------------------------|
| 0x100 | PROBE    | probe addr  | -                             |
| 0x101 | CH_INIT  | chan-id     | init addr                     |
| 0x102 | SEND     | chan-id     | message descriptor addr       |
| 0x103 | RECEIVE  | chan-id     | receive descriptor addr       |
| 0x104 | STATUS   | chan-id     | status addr                   |

Every argument is the physical address of a structure in memory. The
layout of these structures is part of the ABI:

```
struct mchp_ipc_probe {			/* PROBE, written by OpenSBI */
	u32 hw_type;			/* 1: PIC64-HPSC IPC */
	u8  num_channels;
};					/* 8 bytes */

struct mchp_ipc_init {			/* CH_INIT, written by OpenSBI */
	u16 max_msg_size;		/* 64 bytes */
};

struct mchp_ipc_sbi_msg {		/* SEND, read by OpenSBI */
	u64 buf_addr;			/* address of the message data */
	u16 size;			/* message size, 1 to 64 bytes */
	u8  irq_type;			/* unused */
};					/* 16 bytes */

struct mchp_ipc_sbi_rx_msg {		/* RECEIVE */
	struct mchp_ipc_sbi_msg msg;	/* in: buffer and its size,
					 * out: received size */
	u8  irq_type;			/* out: bit 1 message present,
					 *      bit 2 message cleared */
};					/* 24 bytes */

struct mchp_ipc_status {		/* STATUS */
	u32 status;			/* out: bit 0 message present,
					 *      bit 1 message cleared */
	u8  cluster;
};					/* 8 bytes */
```

* **CH_INIT** enables the channel in both directions and its message
  present and message cleared interrupts.
* **SEND** fails if the channel is not idle.
* **RECEIVE** reads and clears the pending events in one shot. On a
  message present event, it copies the received message (at most the
  buffer size given in *msg.size*) to *msg.buf_addr*, writes the copied
  size back to *msg.size* and releases the message. On a message cleared
  event, it acknowledges it. The caller repeats the call until
  *irq_type* reports no event.
* **STATUS** reports the live, unlatched event state of the channel.

Return values:

* **SBI_SUCCESS** on success.
* **SBI_ERR_INVALID_ADDRESS** if an address given by the caller, for a
  structure or for the message data, is outside the memory its domain
  can access.
* **SBI_ERR_NOT_SUPPORTED** for an unknown FID.
* **SBI_ERR_FAILED** for any other error (unknown channel, invalid size,
  busy channel).

SysC RPMI Client
----------------

OpenSBI reads the System Controller (SysC) firmware version over RPMI,
on the M-mode RPMI channel of its AppC partition, and shows it after the
platform name:

    Platform RPMI Version       : v2.3.0

Without the DT node below, or without CONFIG_P64H_RPMI, the line shows
`---`.

M-mode RPMI channel node (the SysC sets up the shared memory):

	p64h_sysc_rpmi_0x441ede80000: p64h_sysc_rpmi@0x441ede80000 {
		compatible = "microchip,pic64hpsc-rpmi-m";
		reg = <0x441 0xede80000 0x0 0x80000>;
	};

The client has two parts:

* `lib/utils/p64h-rpmi/p64h_rpmi_shmem.c`: the shared memory transport.
  It checks the channel layout published by the SysC and sends one
  request at a time, polling for the response (`p64h_rpmi_request()`).
* `lib/utils/p64h-rpmi/p64h_rpmi_services.c`: the SysC services used by
  OpenSBI, for now SYSTEM GET_INFO.

OpenSBI only needs a few SysC services, so they are written on top of
`p64h_rpmi_request()`. A request and its response must each fit in one
queue slot.

[fw_dynamic.md]: ../firmware/fw_dynamic.md
