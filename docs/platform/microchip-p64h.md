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
* **CONFIG_MICROCHIP_P64H_BOOT_STAT**: the AppC boot status described
  below, enabled by default with the platform.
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
describes at least one "microchip,p64h-ipc" node.
It is used by the Linux driver drivers/mailbox/mailbox-mchp-ipc-sbi.c.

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

Boot Status
-----------

OpenSBI is the only writer of the APP_STAT registers of its AppC
partition, which report the boot progress to the System Controller. It
uses the codes of the boot status node (one per partition DTB):

```
	boot_stat {
		compatible = "microchip,pic64hpsc-boot-stat";
		/* core 0 low and high, then core 1 low and high */
		reg = <...>, <...>, <...>, <...>;
		microchip,mmode-boot-completed-codes = <0 16>;
		microchip,stage-boot-completed-codes = <1 2 3>;
		microchip,stage-boot-completed-code-names =
			"bootloader", "supervisor", "user";
	};
```

* **reg**: one 0x1000 entry per APP_STAT register, the low then the high
  register of each of consecutive cores, starting at the core of the
  first enabled hart. At most 16 entries (8 cores).
* **microchip,mmode-boot-completed-codes**: entry *k* is the code of
  hart index *k*, in the order of the enabled harts under /cpus. Each
  hart sets its code just before it enters the next stage, on cold and
  warm boot. The core of the first entry is the first core of *reg*.
* **microchip,stage-boot-completed-codes** and
  **microchip,stage-boot-completed-code-names**: 1 to 4 codes and their
  stage names, each one of "bootloader", "hypervisor", "supervisor" and
  "user". A stage code is set once for the partition.

A code *c* is bit *c % 8* of APP_STAT[*c / 8*]: core *n* has the low
register APP_STAT[*2n*] and the high register APP_STAT[*2n + 1*].
Every code must be in a register of *reg*.

Without the node, or without both code properties, boot status is
disabled. Stage codes without MMODE codes, a count mismatch between the
stage codes and names, an unknown or repeated name, an empty or odd
*reg*, a *reg* of more than 16 entries, a *reg* entry whose size is not
0x1000 or a code outside the registers of *reg* make the node invalid:
OpenSBI prints a message and disables boot status.

S-mode software sets a stage code with the BOOT_STATUS_SET function of
the PIC64-HPSC SBI extension (EID **0x08503634**), which is registered
only when boot status is enabled. It is a PIC64-HPSC extension in the
SBI experimental EID space (0x08000000-0x08FFFFFF), which has no
allocation rules.

| FID   | Name            | a0                                               |
|-------|-----------------|--------------------------------------------------|
| 0x0   | BOOT_STATUS_SET | 0 bootloader, 1 hypervisor, 2 supervisor, 3 user |

Return values:

* **SBI_SUCCESS** on success.
* **SBI_ERR_INVALID_PARAM** if a0 is not a stage.
* **SBI_ERR_NOT_SUPPORTED** if boot status is disabled or if the stage
  is not listed in the node.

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

`p64h_rpmi_request_rc()` is `p64h_rpmi_request()` returning the RPMI
and SysC return codes of the response instead of an error, for callers
which forward them. It retries transfer errors of the SysC (a request
lost before the SysC executed it: rpmi_rc from -65535 to -65533) up to
50 times, all within one overall deadline of `P64H_RPMI_TIMEOUT_MS`
(10 s) taken at entry. It is used at boot only: SYSTEM GET_INFO is sent
once, even though both the MDIO MPXY probe and the platform final init
ask for the version, so a SysC which does not answer costs one wait; a
failure is logged on the console. With the MDIO MPXY channel, the MPXY
probe comes first, so that wait is taken in the probe, on the cold-boot
hart: a SysC which does not answer delays the boot by up to 10 s there.

A request can also be posted with `p64h_rpmi_post()`, which returns
without waiting: it makes one attempt, and returns `SBI_ENOSPC` when
the request queue is full. Its response is collected with
`p64h_rpmi_poll()`, which never waits: it returns `P64H_RPMI_PENDING`
until the response arrives, or `SBI_ETIMEDOUT` once
`P64H_RPMI_POST_TIMEOUT_MS` (1 s) has passed since the post. Only one
request can be outstanding: another request, posted or not, drops the
response of an outstanding post. The post state belongs to its single
caller, the MDIO MPXY channel. `p64h_rpmi_poll()` returns transfer
errors without retrying them. A transfer error acknowledgment matches
the request only if it has the token of the request, or token 0 (sent
by the SysC when the request header was corrupt).

The MDIO MPXY channel (`microchip,p64h-rpmi-mpxy-mdio`) only uses posts,
so that OpenSBI never waits for the SysC in M-mode:

* A send with response of an MDIO service (MDC_CFG, READ, WRITE,
  MMD_READ, MMD_READ_INC, MMD_WRITE) is refused with `SBI_ENOTSUPP`.
* A send without response of an MDIO service posts the request. Any
  post failure, a full request queue included, returns `SBI_EIO`, which
  S-mode sees as `SBI_ERR_IO`: the MPXY layer passes only timeouts and
  I/O errors through, and reports any other error as `SBI_ERR_FAILED`.
* GET_RESP finds the outstanding post by its service only, so the
  S-mode client must send one request at a time on the channel and
  collect its response before the next one (the Linux driver holds one
  lock per channel for this).
* A send with response of message 0xFF (GET_RESP) polls the response
  of the post, and returns `{rpmi_rc, p64h_rc}` and the service data.
  `{RPMI_ERR_BUSY, 0xFFFF0001}` means the response is pending, and
  `{RPMI_ERR_NO_DATA, 0xFFFF0002}` that no post is outstanding for that
  service. The SysC never returns these p64h_rc values.
* On a transfer error, GET_RESP posts the same request again, up to 3
  times and only before the deadline of the first post, and reports it
  as pending meanwhile. After that, the transfer error is returned.
* The channel advertises a send and completion timeout of 1 s
  (`P64H_RPMI_POST_TIMEOUT_MS`): every MDIO access ends with a result
  or an error within it.

[fw_dynamic.md]: ../firmware/fw_dynamic.md
