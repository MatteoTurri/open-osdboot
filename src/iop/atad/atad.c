/*
 * ATA driver: the hard disk on the DEV9 expansion device, through SPEED. It
 * sends ATA commands, moves their data by PIO or DMA, and probes devices
 * on the first call to sceAtaInit. Disks must pass the SCE ID check.
 */

#include <kernel.h>
#include <stdio.h>
#include <sysclib.h>
#include <dev9.h>
#include <atad.h>
#include "atadpriv.h"
#if OSDBOOT_DEBUG
#include <dmacman.h>
#endif

static char __ps2_libinfo__[16] = "PsIIatad    2349";     /* unused, but part of the layout */

ModuleInfo Module = { "atad", 0x0202 };

/* the frequency of the IOP's system clock */
#define IOP_CLOCK           36864000

/* the timeouts of the commands that end in an interrupt */
#define ATA_CMD_TIMEOUT     (30 * IOP_CLOCK)    /* in cycles: 30 s */
#define ATA_ERASE_TIMEOUT   (180 * 1000000)     /* in microseconds, for SECURITY ERASE UNIT */

/* the polls of the status before a wait gives up: about 31 s */
#define ATA_POLL_LIMIT      80

/* the attempts of a DMA transfer that ends in a CRC error */
#define ATA_DMA_TRIES       3

/* how a command moves its data */
#define ATA_TYPE_NONE       0       /* a command the driver does not know */
#define ATA_TYPE_NONDATA    1
#define ATA_TYPE_PIO_IN     2
#define ATA_TYPE_PIO_OUT    3
#define ATA_TYPE_DMA        4
#define ATA_TYPE_RESET      5
#define ATA_TYPE_DIAG       6
#define ATA_TYPE_FEATURE    7       /* given by the subcommand in the feature register */
#define ATA_TYPE_PIO_LONG   8       /* a sector and 4 ECC bytes out */

/* the bits of the event flag */
#define ATA_EV_TIMEOUT      1
#define ATA_EV_COMPLETE     2

struct ata_cmd_info {
	u_char command;
	u_char type;
};

static const struct ata_cmd_info ata_cmd_table[] = {
	{ ATA_C_NOP, ATA_TYPE_NONDATA },
	{ ATA_C_CFA_REQUEST_EXTENDED_ERROR_CODE, ATA_TYPE_NONDATA },
	{ ATA_C_DEVICE_RESET, ATA_TYPE_RESET },
	{ ATA_C_READ_SECTOR, ATA_TYPE_PIO_IN },
	{ ATA_C_WRITE_SECTOR, ATA_TYPE_PIO_OUT },
	{ ATA_C_WRITE_LONG, ATA_TYPE_PIO_LONG },
	{ ATA_C_CFA_WRITE_SECTORS_WITHOUT_ERASE, ATA_TYPE_PIO_OUT },
	{ ATA_C_READ_VERIFY_SECTOR, ATA_TYPE_NONDATA },
	{ ATA_C_SEEK, ATA_TYPE_NONDATA },
	{ ATA_C_CFA_TRANSLATE_SECTOR, ATA_TYPE_PIO_IN },
	{ ATA_C_SCE_SECURITY_CONTROL, ATA_TYPE_FEATURE },    /* looked up by the subcommand */
	{ ATA_C_EXECUTE_DEVICE_DIAGNOSTIC, ATA_TYPE_DIAG },
	{ ATA_C_INITIALIZE_DEVICE_PARAMETERS, ATA_TYPE_NONDATA },
	{ ATA_C_DOWNLOAD_MICROCODE, ATA_TYPE_PIO_OUT },
	{ ATA_C_IDENTIFY_PACKET_DEVICE, ATA_TYPE_PIO_IN },
	{ ATA_C_SMART, ATA_TYPE_FEATURE },    /* looked up by the subcommand */
	{ ATA_C_CFA_ERASE_SECTORS, ATA_TYPE_NONDATA },
	{ ATA_C_READ_MULTIPLE, ATA_TYPE_PIO_IN },
	{ ATA_C_WRITE_MULTIPLE, ATA_TYPE_PIO_OUT },
	{ ATA_C_SET_MULTIPLE_MODE, ATA_TYPE_NONDATA },
	{ ATA_C_READ_DMA, ATA_TYPE_DMA },
	{ ATA_C_WRITE_DMA, ATA_TYPE_DMA },
	{ ATA_C_READ_DMA_EXT, ATA_TYPE_DMA },     /* on the disks with 48-bit LBA */
	{ ATA_C_WRITE_DMA_EXT, ATA_TYPE_DMA },
	{ ATA_C_CFA_WRITE_MULTIPLE_WITHOUT_ERASE, ATA_TYPE_PIO_OUT },
	{ ATA_C_GET_MEDIA_STATUS, ATA_TYPE_NONDATA },
	{ ATA_C_MEDIA_LOCK, ATA_TYPE_NONDATA },
	{ ATA_C_MEDIA_UNLOCK, ATA_TYPE_NONDATA },
	{ ATA_C_STANDBY_IMMEDIATE, ATA_TYPE_NONDATA },
	{ ATA_C_IDLE_IMMEDIATE, ATA_TYPE_NONDATA },
	{ ATA_C_STANDBY, ATA_TYPE_NONDATA },
	{ ATA_C_IDLE, ATA_TYPE_NONDATA },
	{ ATA_C_READ_BUFFER, ATA_TYPE_PIO_IN },
	{ ATA_C_CHECK_POWER_MODE, ATA_TYPE_NONDATA },
	{ ATA_C_SLEEP, ATA_TYPE_NONDATA },
	{ ATA_C_FLUSH_CACHE, ATA_TYPE_NONDATA },
	{ ATA_C_WRITE_BUFFER, ATA_TYPE_PIO_OUT },
	{ ATA_C_IDENTIFY_DEVICE, ATA_TYPE_PIO_IN },
	{ ATA_C_MEDIA_EJECT, ATA_TYPE_NONDATA },
	{ ATA_C_SET_FEATURES, ATA_TYPE_NONDATA },
	{ ATA_C_SECURITY_SET_PASSWORD, ATA_TYPE_PIO_OUT },
	{ ATA_C_SECURITY_UNLOCK, ATA_TYPE_PIO_OUT },
	{ ATA_C_SECURITY_ERASE_PREPARE, ATA_TYPE_NONDATA },
	{ ATA_C_SECURITY_ERASE_UNIT, ATA_TYPE_PIO_OUT },
	{ ATA_C_SECURITY_FREEZE_LOCK, ATA_TYPE_NONDATA },
	{ ATA_C_SECURITY_DISABLE_PASSWORD, ATA_TYPE_PIO_OUT },
	{ ATA_C_READ_NATIVE_MAX_ADDRESS, ATA_TYPE_NONDATA },
	{ ATA_C_SET_MAX_ADDRESS, ATA_TYPE_NONDATA },
};

#define ATA_CMD_TABLE_SIZE  (sizeof(ata_cmd_table) / sizeof(ata_cmd_table[0]))

static const struct ata_cmd_info sec_ctrl_cmd_table[] = {
	{ ATA_SCE_IDENTIFY_DRIVE, ATA_TYPE_PIO_IN },
	{ ATA_SCE_SECURITY_ERASE_PREPARE, ATA_TYPE_NONDATA },
	{ ATA_SCE_SECURITY_ERASE_UNIT, ATA_TYPE_NONDATA },
	{ ATA_SCE_SECURITY_FREEZE_LOCK, ATA_TYPE_NONDATA },
	{ ATA_SCE_SECURITY_SET_PASSWORD, ATA_TYPE_PIO_OUT },
	{ ATA_SCE_SECURITY_UNLOCK, ATA_TYPE_PIO_OUT },
	{ ATA_SCE_SECURITY_WRITE_ID, ATA_TYPE_PIO_OUT },
	{ ATA_SCE_SECURITY_READ_ID, ATA_TYPE_PIO_IN },
};

#define SEC_CTRL_CMD_TABLE_SIZE (sizeof(sec_ctrl_cmd_table) / sizeof(sec_ctrl_cmd_table[0]))

static const struct ata_cmd_info smart_cmd_table[] = {
	{ ATA_S_SMART_READ_DATA, ATA_TYPE_PIO_IN },
	{ ATA_S_SMART_ENABLE_DISABLE_AUTOSAVE, ATA_TYPE_NONDATA },
	{ ATA_S_SMART_SAVE_ATTRIBUTE_VALUES, ATA_TYPE_NONDATA },
	{ ATA_S_SMART_EXECUTE_OFF_LINE_IMMEDIATE, ATA_TYPE_NONDATA },
	{ ATA_S_SMART_READ_LOG, ATA_TYPE_PIO_IN },
	{ ATA_S_SMART_WRITE_LOG, ATA_TYPE_PIO_OUT },
	{ ATA_S_SMART_ENABLE_OPERATIONS, ATA_TYPE_NONDATA },
	{ ATA_S_SMART_DISABLE_OPERATIONS, ATA_TYPE_NONDATA },
	{ ATA_S_SMART_RETURN_STATUS, ATA_TYPE_NONDATA },
};

#define SMART_CMD_TABLE_SIZE (sizeof(smart_cmd_table) / sizeof(smart_cmd_table[0]))

/* the command in progress, from sceAtaExecCmd() to sceAtaWaitResult() */
struct ata_cmd_state {
	u_int type;             /* ATA_TYPE_* */
	union {
		void *buf;
		u_char *buf8;
		u_short *buf16;
	} u;
	u_int blkcount;         /* sectors still to move */
	int dir;                /* ATA_DIR_* */
};

extern struct _iop_library _exp_atad;

static int ata_devinfo_init = 0;
static int ata_evflg;
static ata_devinfo_t atad_devinfo[ATA_MAX_DEVICES];
static struct ata_cmd_state atad_cmd_state;
static u_short ata_param[ATA_SECTOR_SIZE / 2];  /* the IDENTIFY data, and the passwords sent */

/*
 * The transfers use the 48-bit commands on the disks that have them, as
 * PS2SDK's driver does: they reach beyond 128 GiB, and some third-party
 * adapters never end a 28-bit READ DMA. The exception is the PSX, whose disk
 * interface claims the 48-bit commands but does not handle them well.
 */
static int ata_third_party;
static int ata_no_ext;                      /* a PSX */
static int ata_dma_ext[ATA_MAX_DEVICES];    /* READ/WRITE DMA EXT for this disk */
#if OSDBOOT_DEBUG
static u_short ata_log_cmd;     /* the command in progress */
static u_short ata_log_feature; /* and its subcommand, for 0x8e and 0xb0 */
static int ata_log_dma;         /* the DMA transfers that ended well */
static int ata_drained;         /* ata_drain() follows the first read that fails */
static u_int ata_drain_buf[ATA_SECTOR_SIZE / 4];
static int ata_dbuf_logged;
#endif

/* Handles the interrupt of the ATA device, or a change of the card. */
static int ata_intr_cb(int flag)
{
	int i;

	if (flag == DEV9_INTR_CARD_CHANGE) {
		for (i = 0; i < ATA_MAX_DEVICES; i++) {
			memset(&atad_devinfo[i], 0, sizeof(ata_devinfo_t));
		}
	} else {
		SpdIntrDisable(SPD_INTR_ATA);
		iSetEventFlag(ata_evflg, ATA_EV_COMPLETE);
	}
	return 1;
}

static u_int ata_alarm_cb(void *arg)
{
	iSetEventFlag(ata_evflg, ATA_EV_TIMEOUT);
	return 0;
}

int sceAtaGetError(void)
{
	return ATA_REGS->r_error & 0xff;
}

/* Increases the interval every ten polls, up to one second. */
static inline void ata_poll_delay(u_int i)
{
	int delay;

	switch (i / 10) {
	case 0:
		return;
	case 1:
		delay = 100;
		break;
	case 2:
		delay = 1000;
		break;
	case 3:
		delay = 10000;
		break;
	case 4:
		delay = 100000;
		break;
	default:
		delay = 1000000;
		break;
	}
	DelayThread(delay);
}

/* Waits for the device to clear BSY, ever more slowly, for about 30 seconds. */
static int ata_wait_busy(void)
{
	u_int i;

	for (i = 0; i < ATA_POLL_LIMIT; i++) {
		if (!(SPD_REG16(ATA_R_ALT_STATUS) & ATA_STAT_BUSY)) {
			return 0;
		}
		ata_poll_delay(i);
	}
	DPRINTF(("ata: busy, status %02x\n", SPD_REG16(ATA_R_ALT_STATUS) & 0xff));
	printf("ATA: error: wait busy, timedout.\n");
	return ATA_RES_ERR_TIMEOUT;
}

/* Waits for the device to clear BSY and DRQ. */
static int ata_wait_bus_busy(void)
{
	u_int i;

	for (i = 0; i < ATA_POLL_LIMIT; i++) {
		if (!(SPD_REG16(ATA_R_ALT_STATUS) & (ATA_STAT_BUSY | ATA_STAT_DRQ))) {
			return 0;
		}
		ata_poll_delay(i);
	}
	DPRINTF(("ata: busy, status %02x\n", SPD_REG16(ATA_R_ALT_STATUS) & 0xff));
	printf("ATA: error: wait busbusy, timedout.\n");
	return ATA_RES_ERR_TIMEOUT;
}

static int ata_device_select(int device)
{
	int res;

	if ((res = ata_wait_bus_busy()) < 0) {
		return res;
	}
	if (((ATA_REGS->r_select >> 4) & 1) == device) {
		return 0;
	}
	ATA_REGS->r_select = device ? ATA_SEL_DEV1 : 0;
	SPD_REG16(ATA_R_ALT_STATUS);  /* the alternate status, read only to give the device time to settle */
	return ata_wait_bus_busy();
}

/* Starts a command; blkcount is the number of sectors it moves. sceAtaWaitResult() finishes it. */
int sceAtaExecCmd(void *buf, u_int blkcount, u_short feature, u_short nsector, u_short sector, u_short lcyl,
    u_short hcyl, u_short select, u_short command)
{
	SysClock clock;
	int res;
	int i;
	int type;
	int using_timeout;

	ClearEventFlag(ata_evflg, 0);
#if OSDBOOT_DEBUG
	ata_log_cmd = command;
	ata_log_feature = feature;
#endif
	if (!atad_devinfo[(select & ATA_SEL_DEV1) >> 4].exists) {
		return ATA_RES_ERR_NODEV;
	}
	if ((res = ata_device_select((select >> 4) & 1)) != 0) {
		return res;
	}

	/* the commands with subcommands are looked up by the subcommand */
	switch (command) {
	case ATA_C_SCE_SECURITY_CONTROL:
		for (i = 0; i < SEC_CTRL_CMD_TABLE_SIZE; i++) {
			if (sec_ctrl_cmd_table[i].command == feature) {
				type = sec_ctrl_cmd_table[i].type;
				goto sec_ctrl_done;
			}
		}
		type = ATA_TYPE_NONE;
sec_ctrl_done:
		atad_cmd_state.type = type;
		break;
	case ATA_C_SMART:
		for (i = 0; i < SMART_CMD_TABLE_SIZE; i++) {
			if (smart_cmd_table[i].command == feature) {
				type = smart_cmd_table[i].type;
				goto smart_done;
			}
		}
		type = ATA_TYPE_NONE;
smart_done:
		atad_cmd_state.type = type;
		break;
	default:
		for (i = 0; i < ATA_CMD_TABLE_SIZE; i++) {
			if (ata_cmd_table[i].command == command) {
				type = ata_cmd_table[i].type;
				goto cmd_done;
			}
		}
		type = ATA_TYPE_NONE;
cmd_done:
		atad_cmd_state.type = type;
		break;
	}
	if (!atad_cmd_state.type) {
		return ATA_RES_ERR_CMD;
	}
	atad_cmd_state.u.buf = buf;
	atad_cmd_state.blkcount = blkcount;

	/* only a few commands may be sent to a device that is not ready */
	if (!(SPD_REG16(ATA_R_ALT_STATUS) & ATA_STAT_READY)) {
		switch (command) {
		case ATA_C_DEVICE_RESET:
		case ATA_C_EXECUTE_DEVICE_DIAGNOSTIC:
		case ATA_C_INITIALIZE_DEVICE_PARAMETERS:
		case ATA_C_PACKET: /* redundant as written */
		case ATA_C_IDENTIFY_PACKET_DEVICE:
			break;
		default:
			DPRINTF(("ata: cmd %02x, status %02x\n", command, SPD_REG16(ATA_R_ALT_STATUS) & 0xff));
			printf("ATA: error: device not ready\n");
			return ATA_RES_ERR_NOTREADY;
		}
	}

	/* the commands that end in an interrupt get a timeout */
	switch (atad_cmd_state.type) {
	case ATA_TYPE_DMA:
		atad_cmd_state.dir = (command != ATA_C_READ_DMA && command != ATA_C_READ_DMA_EXT);
		/* fall through */
	case ATA_TYPE_NONDATA:
	case ATA_TYPE_DIAG:
		using_timeout = 1;
		break;
	default:
		using_timeout = 0;
		break;
	}
	if (using_timeout) {
		if (command == ATA_C_SCE_SECURITY_CONTROL && feature == ATA_SCE_SECURITY_ERASE_UNIT) {
			USec2SysClock(ATA_ERASE_TIMEOUT, &clock);
		} else {
			clock.hi = 0;
			clock.low = ATA_CMD_TIMEOUT;
		}
		if ((res = SetAlarm(&clock, ata_alarm_cb, NULL)) < 0) {
			return res;
		}
	}
	if (atad_cmd_state.type == ATA_TYPE_NONDATA) {
		SpdIntrEnable(SPD_INTR_ATA0);
	}

	SPD_REG16(ATA_R_CONTROL) = using_timeout ? 0 : ATA_CTL_NIEN;
	if (command == ATA_C_READ_DMA_EXT || command == ATA_C_WRITE_DMA_EXT) {
		/* 48-bit LBA: the high byte of each register first, then the low one */
		ATA_REGS->r_feature = feature >> 8;
		ATA_REGS->r_nsector = nsector >> 8;
		ATA_REGS->r_sector = sector >> 8;
		ATA_REGS->r_lcyl = lcyl >> 8;
		ATA_REGS->r_hcyl = hcyl >> 8;
		feature &= 0xff;
		nsector &= 0xff;
		sector &= 0xff;
		lcyl &= 0xff;
		hcyl &= 0xff;
	}
	ATA_REGS->r_feature = feature;
	ATA_REGS->r_nsector = nsector;
	ATA_REGS->r_sector = sector;
	ATA_REGS->r_lcyl = lcyl;
	ATA_REGS->r_hcyl = hcyl;
	ATA_REGS->r_select = select;
	ATA_REGS->r_command = command;
	SPD_REG8(SPD_R_PIO_DIR) = SPD_PIO_LED;     /* the disk light on */
	SPD_REG8(SPD_R_PIO_DATA) = 0;
	return 0;
}

/* Moves a sector, or a sector and its ECC bytes, between the buffer and the device. */
static int ata_pio_transfer(struct ata_cmd_state *cmd_state)
{
	u_short stat;
	int i;

	stat = SPD_REG16(ATA_R_STATUS);
	if (stat & ATA_STAT_ERR) {
		printf("ATA: error: cmd err 0x%02x, 0x%02x\n", (char)stat, (u_char)sceAtaGetError());
		return ATA_RES_ERR_IO;
	}
	if (!(stat & ATA_STAT_DRQ)) {
		return ATA_RES_ERR_NODATA;
	}
	switch (cmd_state->type) {
	case ATA_TYPE_PIO_OUT:
		for (i = 0; i < ATA_SECTOR_SIZE / 2; i++) {
			SPD_REG16(ATA_R_DATA) = *cmd_state->u.buf16++;
		}
		break;
	case ATA_TYPE_PIO_IN:
		for (i = 0; i < ATA_SECTOR_SIZE / 2; i++) {
			*cmd_state->u.buf16++ = SPD_REG16(ATA_R_DATA);
		}
		break;
	case ATA_TYPE_PIO_LONG:
		for (i = 0; i < ATA_SECTOR_SIZE / 2; i++) {
			SPD_REG16(ATA_R_DATA) = *cmd_state->u.buf16++;
		}
		for (i = 0; i < 4; i++) {
			SPD_REG16(ATA_R_DATA) = *cmd_state->u.buf8++;
		}
		break;
	}
	return 0;
}

/* Moves the sectors of a DMA command, as many at a time as the data buffer holds. */
static int ata_dma_run(void *buf, u_int blkcount, int dir)
{
	u_int count;
	u_int size;
	u_long bits;
	int stat;
	int res;
	int i;

	while (blkcount) {
		for (i = 0; i < 20; i++) {
			if ((count = SPD_REG16(SPD_R_DBUF_STAT) & SPD_DBUF_NSECTORS)) {
				break;
			}
		}
		if (!count) {
			SpdIntrEnable(SPD_INTR_ATA);
			WaitEventFlag(ata_evflg, ATA_EV_TIMEOUT | ATA_EV_COMPLETE, WEF_OR | WEF_CLEAR, &bits);
			if (bits & ATA_EV_TIMEOUT) {
				DPRINTF(("ata: buffer %04x, intr %04x, mask %04x\n", SPD_REG16(SPD_R_DBUF_STAT),
				    SPD_REG16(SPD_R_INTR_STAT), SPD_REG16(SPD_R_INTR_MASK)));
				printf("ATA: error: DmaRun, ata timedout\n");
				return ATA_RES_ERR_TIMEOUT;
			}
			if (!(SPD_REG16(SPD_R_INTR_STAT) & SPD_INTR_ATA1)) {
				if (SPD_REG16(ATA_R_ALT_STATUS) & ATA_STAT_ERR) {
					stat = SPD_REG16(ATA_R_STATUS);
					printf("ATA: error: cmd err 0x%02x, 0x%02x, while DmaRun\n", (char)stat,
					    (u_char)sceAtaGetError());
					return (sceAtaGetError() & ATA_ERR_ICRC) ? ATA_RES_ERR_ICRC : ATA_RES_ERR_IO;
				}
				printf("ATA: warning: ata intr without error.\n");
				continue;
			}
			count = SPD_REG16(SPD_R_DBUF_STAT) & SPD_DBUF_NSECTORS;
		}
		if (count > blkcount) {
			count = blkcount;
		}
		size = count * ATA_SECTOR_SIZE;
		/* bcr: blocks << 16 | words a block */
		if ((res = SpdDmaTransfer(SPD_DMA_ATA, buf, DMA8_BLOCKS(size / ATA_DMA_BLOCK, ATA_DMA_BLOCK), dir))
		    < 0) {
			return res;
		}
		buf = (char *)buf + size;
		blkcount -= count;
	}
	return 0;
}

/* Finishes the command sceAtaExecCmd() started: moves its data and waits for its end. */
int sceAtaWaitResult(void)
{
	struct ata_cmd_state *cmd_state = &atad_cmd_state;
	volatile int stat;
	u_long bits;
	int res;
	int i;

	res = 0;
	if (cmd_state->type == ATA_TYPE_NONDATA || cmd_state->type == ATA_TYPE_DIAG) {
		WaitEventFlag(ata_evflg, ATA_EV_TIMEOUT | ATA_EV_COMPLETE, WEF_OR | WEF_CLEAR, &bits);
		if (bits & ATA_EV_TIMEOUT) {
			printf("ATA: error: ata timedout while non data command\n");
			res = ATA_RES_ERR_TIMEOUT;
		}
	} else if (cmd_state->type == ATA_TYPE_DMA) {
		if ((res = ata_dma_run(cmd_state->u.buf, cmd_state->blkcount, cmd_state->dir)) != 0) {
			goto finish;
		}
		for (i = 0; i < 100; i++) {
			if ((stat = SPD_REG16(SPD_R_INTR_STAT) & SPD_INTR_ATA0)) {
				break;
			}
		}
		if (!stat) {
			SpdIntrEnable(SPD_INTR_ATA0);
			WaitEventFlag(ata_evflg, ATA_EV_TIMEOUT | ATA_EV_COMPLETE, WEF_OR | WEF_CLEAR, &bits);
			if (bits & ATA_EV_TIMEOUT) {
				printf("ATA: error: ata timedout, buffer stat %04x\n", SPD_REG16(SPD_R_DBUF_STAT));
				res = ATA_RES_ERR_TIMEOUT;
				printf("ATA: error: istat %x, ienable %x\n", SPD_REG16(SPD_R_INTR_STAT),
				    SPD_REG16(SPD_R_INTR_MASK));
			}
		}
	} else {
		/* the alternate status, read only to give the device time to settle */
		stat = SPD_REG16(ATA_R_ALT_STATUS);
		if ((res = ata_wait_busy()) < 0) {
			goto finish;
		}
		while (cmd_state->blkcount--) {
			if ((res = ata_pio_transfer(cmd_state)) < 0) {
				goto finish;
			}
			if ((res = ata_wait_busy()) < 0) {
				goto finish;
			}
		}
	}
	if (!res) {
		stat = SPD_REG16(ATA_R_STATUS);
		if (stat & ATA_STAT_BUSY) {
			res = ata_wait_busy();
			stat = SPD_REG16(ATA_R_STATUS);
		}
		if (stat & ATA_STAT_ERR) {
			printf("ATA: error: cmd err 0x%02x, 0x%02x\n", (char)stat, (u_char)sceAtaGetError());
			res = ATA_RES_ERR_IO;
			if (cmd_state->type == ATA_TYPE_DMA && (sceAtaGetError() & ATA_ERR_ICRC)) {
				res = ATA_RES_ERR_ICRC;
			}
		}
	}
finish:
	CancelAlarm(ata_alarm_cb, NULL);
	SPD_REG8(SPD_R_PIO_DIR) = SPD_PIO_LED;     /* the disk light off */
	SPD_REG8(SPD_R_PIO_DATA) = SPD_PIO_LED;
	if (res) {
		DPRINTF(("ata: cmd %02x/%02x, status %02x, error %02x, intr %04x\n", ata_log_cmd, ata_log_feature,
		    SPD_REG16(ATA_R_ALT_STATUS) & 0xff, sceAtaGetError(), SPD_REG16(SPD_R_INTR_STAT)));
		printf("ATA: error: ATA failed, %d\n", res);
	}
#if OSDBOOT_DEBUG
	else if (cmd_state->type == ATA_TYPE_DMA && ata_log_dma++ == 0) {
		DPRINTF(("ata: first DMA transfer done, cmd %02x\n", ata_log_cmd));
	}
#endif
	return res;
}

/* Resets the ATA interface of SPEED and the devices on it. */
static int ata_bus_reset(void)
{
#if OSDBOOT_DEBUG
	int stat, res;

	stat = SPD_REG16(ATA_R_ALT_STATUS) & 0xff;
#endif
	SPD_REG16(SPD_R_IF_CTRL) = SPD_IF_ATA_RESET;
	DelayThread(100);
	SPD_REG16(SPD_R_IF_CTRL) = SPD_IF_MODE;
	DelayThread(3000);
#if OSDBOOT_DEBUG
	res = ata_wait_busy();
	DPRINTF(("ata: bus reset %d, status %02x, before %02x\n", res, SPD_REG16(ATA_R_ALT_STATUS) & 0xff, stat));
	return res;
#else
	return ata_wait_busy();
#endif
}

int sceAtaSoftReset(void)
{
	if (SPD_REG16(ATA_R_ALT_STATUS) & ATA_STAT_BUSY) {
		return ATA_RES_ERR_NOTREADY;
	}
	SPD_REG16(ATA_R_CONTROL) = ATA_CTL_SRST | ATA_CTL_NIEN;
	DelayThread(100);
	SPD_REG16(ATA_R_CONTROL) = ATA_CTL_NIEN;
	DelayThread(3000);
	return ata_wait_busy();
}

int sceAtaFlushCache(int device)
{
	int res;

	if (!(res = sceAtaExecCmd(NULL, 1, 0, 0, 0, 0, 0, ATA_SEL_DEV(device), ATA_C_FLUSH_CACHE))) {
		res = sceAtaWaitResult();
	}
	return res;
}

int sceAtaIdle(int device, int period)
{
	int res;

	if (!(res = sceAtaExecCmd(NULL, 1, 0, period & 0xff, 0, 0, 0, ATA_SEL_DEV(device), ATA_C_IDLE))) {
		res = sceAtaWaitResult();
	}
	return res;
}

static int ata_device_identify(int device, void *info)
{
	int res;

	if (!(res = sceAtaExecCmd(info, 1, 0, 0, 0, 0, 0, ATA_SEL_DEV(device), ATA_C_IDENTIFY_DEVICE))) {
		res = sceAtaWaitResult();
	}
	return res;
}

static int ata_device_pkt_identify(int device, void *info)
{
	int res;

	if (!(res = sceAtaExecCmd(info, 1, 0, 0, 0, 0, 0, ATA_SEL_DEV(device), ATA_C_IDENTIFY_PACKET_DEVICE))) {
		res = sceAtaWaitResult();
	}
	return res;
}

int sceAtaGetSceId(int device, void *data)
{
	int res;

	if (!(res = sceAtaExecCmd(data, 1, ATA_SCE_IDENTIFY_DRIVE, 0, 0, 0, 0, ATA_SEL_DEV(device),
	          ATA_C_SCE_SECURITY_CONTROL))) {
		res = sceAtaWaitResult();
	}
	return res;
}

static int ata_device_smart_enable(int device)
{
	int res;

	if (!(res = sceAtaExecCmd(NULL, 1, ATA_S_SMART_ENABLE_OPERATIONS, 0, 0, ATA_SMART_LCYL, ATA_SMART_HCYL,
	          ATA_SEL_DEV(device), ATA_C_SMART))) {
		res = sceAtaWaitResult();
	}
	return res;
}

int sceAtaSmartSaveAttr(int device)
{
	int res;

	if (!(res = sceAtaExecCmd(NULL, 1, ATA_S_SMART_SAVE_ATTRIBUTE_VALUES, 0, 0, ATA_SMART_LCYL, ATA_SMART_HCYL,
	          ATA_SEL_DEV(device), ATA_C_SMART))) {
		res = sceAtaWaitResult();
	}
	return res;
}

/* Returns 1 if the disk reports that an attribute exceeded its threshold. */
int sceAtaSmartReturnStatus(int device)
{
	int res;

	if (!(res = sceAtaExecCmd(NULL, 1, ATA_S_SMART_RETURN_STATUS, 0, 0, ATA_SMART_LCYL, ATA_SMART_HCYL,
	          ATA_SEL_DEV(device), ATA_C_SMART))
	    && !(res = sceAtaWaitResult())) {
		if ((ATA_REGS->r_lcyl & 0xff) != ATA_SMART_LCYL || (ATA_REGS->r_hcyl & 0xff) != ATA_SMART_HCYL) {
			printf("ATA: error: SMART report exceeded threshold.\n");
			res = 1;
		}
	}
	return res;
}

static int ata_device_set_transfer_mode(int device, u_char type, u_char mode)
{
	int res;

	if ((res = sceAtaExecCmd(NULL, 1, ATA_SETF_XFER_MODE, mode | type, 0, 0, 0, ATA_SEL_DEV(device),
	         ATA_C_SET_FEATURES))
	    != 0) {
		return res;
	}
	if ((res = sceAtaWaitResult()) != 0) {
		return res;
	}
	switch (type) {
	case ATA_XFER_MODE_PIO:
		ata_pio_mode(mode);
		break;
	case ATA_XFER_MODE_MWDMA:
		ata_multiword_dma_mode(mode);
		break;
	case ATA_XFER_MODE_UDMA:
		ata_ultra_dma_mode(mode);
		break;
	}
	return 0;
}

/* Starts and finishes a DMA transfer of n sectors, 256 at most. */
static int ata_rw(int device, void *buf, u_int lba, u_int n, int dir)
{
	int res;
#if OSDBOOT_DEBUG
	u_short before;

	before = SPD_REG16(SPD_R_DBUF_STAT);
#endif
	ata_set_dir(dir);
#if OSDBOOT_DEBUG
	if (ata_third_party && !ata_dbuf_logged) {
		/* whether the buffer register reads back the reset written to it */
		ata_dbuf_logged = 1;
		DPRINTF(("ata: buffer %04x, %04x after the reset\n", before, SPD_REG16(SPD_R_DBUF_STAT)));
	}
#endif
	if (ata_dma_ext[device]) {
		/* the high byte of each register: count bits 8-15, LBA bits 24-31, 32-39, 40-47 */
		res = sceAtaExecCmd(buf, n, 0, n, (lba >> 16 & 0xff00) | (lba & 0xff), (lba >> 8) & 0xff,
		    (lba >> 16) & 0xff, ATA_SEL_DEV(device) | ATA_SEL_LBA,
		    dir ? ATA_C_WRITE_DMA_EXT : ATA_C_READ_DMA_EXT);
	} else {
		res = sceAtaExecCmd(buf, n, 0, n & 0xff, lba & 0xff, (lba >> 8) & 0xff, (lba >> 16) & 0xff,
		    ((lba >> 24) & 0xf) | ATA_SEL_DEV(device) | ATA_SEL_LBA, dir ? ATA_C_WRITE_DMA : ATA_C_READ_DMA);
	}
	if (!res) {
		res = sceAtaWaitResult();
	}
	return res;
}

#if OSDBOOT_DEBUG
/*
 * Moves one sector from the data buffer, as SpdDmaTransfer() does, but gives
 * up after 1 s: a buffer that claims sectors it does not have never ends the
 * DMA.
 */
static int ata_drain_sector(void)
{
	int i;

	SPD_REG16(SPD_R_DMA_CTRL) = (SPD_DMA_ATA & DMA_CTRL_DEV_MASK) | DMA_CTRL_ATA;
	DMA8_MADR = (u_int)ata_drain_buf;
	DMA8_BCR = DMA8_BLOCKS(ATA_SECTOR_SIZE / ATA_DMA_BLOCK, ATA_DMA_BLOCK);
	DMA8_CHCR = ATA_DIR_READ | CHCR_BIT30 | DMAC_CHCR_TR | DMAC_CHCR_BLOCK;
	for (i = 0; i < 100; i++) {
		if (!(DMA8_CHCR & DMAC_CHCR_TR)) {
			return 0;
		}
		DelayThread(10000);
	}
	DMA8_CHCR = 0;
	return -1;
}

/*
 * After a read that did not end: takes the sectors the device still sends,
 * until it is no longer busy, 5 s pass without data, the DMA stalls, or 300
 * sectors came, and says how many came and how they begin.
 */
static void ata_drain(void)
{
	u_int total, idle;

	DPRINTF(("ata: drain: status %02x, buffer %04x, intr %04x\n", SPD_REG16(ATA_R_ALT_STATUS) & 0xff,
	    SPD_REG16(SPD_R_DBUF_STAT), SPD_REG16(SPD_R_INTR_STAT)));
	total = 0;
	idle = 0;
	while (total < 300 && idle < 500) {
		if (!(SPD_REG16(SPD_R_DBUF_STAT) & SPD_DBUF_NSECTORS)) {
			if (!(SPD_REG16(ATA_R_ALT_STATUS) & ATA_STAT_BUSY)) {
				break;
			}
			DelayThread(10000);
			idle++;
			continue;
		}
		if (ata_drain_sector()) {
			DPRINTF(("ata: drain: the DMA stalled, buffer %04x\n", SPD_REG16(SPD_R_DBUF_STAT)));
			break;
		}
		if (total < 6) {
			DPRINTF(("ata: drain: sector %u: %08x %08x\n", total, ata_drain_buf[0], ata_drain_buf[1]));
		}
		total++;
		idle = 0;
	}
	DPRINTF(("ata: drain: %u sectors, last %08x %08x, status %02x, buffer %04x, intr %04x\n", total,
	    ata_drain_buf[0], ata_drain_buf[1], SPD_REG16(ATA_R_ALT_STATUS) & 0xff, SPD_REG16(SPD_R_DBUF_STAT),
	    SPD_REG16(SPD_R_INTR_STAT)));
}
#endif

int sceAtaDmaTransfer(int device, void *buf, u_int lba, u_int nsectors, int dir)
{
	u_int len;
	int tries;
	int res;

	res = 0;
	while (!res && nsectors) {
		len = nsectors;
		if (len > ATA_MAX_NSECTOR) {
			len = ATA_MAX_NSECTOR;
		}
		res = ata_rw(device, buf, lba, len, dir);
		for (tries = 1; res == ATA_RES_ERR_ICRC && tries < ATA_DMA_TRIES; tries++) {
			SPD_REG16(SPD_R_IF_CTRL) &= ~SPD_IF_DMA_ENABLE;
			DPRINTF(("ata: dev%d CRC error at %x, again\n", device, lba));
			res = ata_rw(device, buf, lba, len, dir);
		}
#if OSDBOOT_DEBUG
		if (res && ata_third_party && !ata_drained && !dir) {
			/* once: what the device still sends, then the same read again */
			ata_drained = 1;
			ata_drain();
			res = ata_rw(device, buf, lba, len, dir);
			DPRINTF(("ata: dev%d read again at %x: %d\n", device, lba, res));
		}
#endif
		if (res) {
			DPRINTF(("ata: dev%d DMA %s at %x: %d\n", device, dir ? "write" : "read", lba, res));
		}
		buf = (char *)buf + len * ATA_SECTOR_SIZE;
		lba += len;
		nsectors -= len;
	}
	return res;
}

/* Reads the security status of the device again. */
static void ata_get_security_status(int device)
{
	if (!ata_device_identify(device, ata_param)) {
		atad_devinfo[device].security_status = ata_param[ATA_ID_SECURITY_STATUS];
	}
}

int sceAtaSecuritySetPassword(int device, void *password)
{
	int res;

	if (atad_devinfo[device].security_status & ATA_F_SEC_ENABLED) {
		return 0;
	}
	printf("ATA: warning: lock hdd.\n");
	memset(ata_param, 0, sizeof(ata_param));
	memcpy(&ata_param[1], password, ATA_PASSWORD_SIZE);
	if (!(res = sceAtaExecCmd(ata_param, 1, ATA_SCE_SECURITY_SET_PASSWORD, 0, 0, 0, 0, ATA_SEL_DEV(device),
	          ATA_C_SCE_SECURITY_CONTROL))) {
		res = sceAtaWaitResult();
	}
	ata_get_security_status(device);
	return res;
}

int sceAtaSecurityUnLock(int device, void *password)
{
	int res;

	if (!(atad_devinfo[device].security_status & ATA_F_SEC_LOCKED)) {
		return 0;
	}
	memset(ata_param, 0, sizeof(ata_param));
	ata_param[0] = 0;   /* redundant as written */
	memcpy(&ata_param[1], password, ATA_PASSWORD_SIZE);
	if ((res = sceAtaExecCmd(ata_param, 1, ATA_SCE_SECURITY_UNLOCK, 0, 0, 0, 0, ATA_SEL_DEV(device),
	         ATA_C_SCE_SECURITY_CONTROL))
	    != 0) {
		return res;
	}
	if ((res = sceAtaWaitResult()) != 0) {
		return res;
	}
	ata_get_security_status(device);
	if (!(atad_devinfo[device].security_status & ATA_F_SEC_LOCKED)) {
		return 0;
	}
	return ATA_RES_ERR_LOCKED;
}

int sceAtaSecurityEraseUnit(int device)
{
	int res;

	if (!(atad_devinfo[device].security_status & ATA_F_SEC_ENABLED)
	    || !(atad_devinfo[device].security_status & ATA_F_SEC_LOCKED)) {
		return 0;
	}
	printf("ATA: warning: raw format.\n");
	if (!(res = sceAtaExecCmd(NULL, 1, ATA_SCE_SECURITY_ERASE_PREPARE, 0, 0, 0, 0, ATA_SEL_DEV(device),
	          ATA_C_SCE_SECURITY_CONTROL))) {
		res = sceAtaWaitResult();
	}
	if (!res) {
		if (!(res = sceAtaExecCmd(NULL, 1, ATA_SCE_SECURITY_ERASE_UNIT, 0, 0, 0, 0, ATA_SEL_DEV(device),
		          ATA_C_SCE_SECURITY_CONTROL))) {
			res = sceAtaWaitResult();
		}
	}
	ata_get_security_status(device);
	return res;
}

/* Reads the signature a device leaves after a reset: a disk or an ATAPI device. */
static void ata_device_probe(ata_devinfo_t *devinfo)
{
	u_char nsector, sector, lcyl, hcyl, select;

	devinfo->exists = 0;
	devinfo->has_packet = ATA_DEVICE_UNKNOWN;
	if (SPD_REG16(ATA_R_ALT_STATUS) & (ATA_STAT_BUSY | ATA_STAT_DRQ)) {
		DPRINTF(("ata: dev%d busy, status %02x\n", devinfo - atad_devinfo, SPD_REG16(ATA_R_ALT_STATUS) & 0xff));
		return;
	}
	nsector = ATA_REGS->r_nsector;
	sector = ATA_REGS->r_sector;
	lcyl = ATA_REGS->r_lcyl;
	hcyl = ATA_REGS->r_hcyl;
	select = ATA_REGS->r_select;
	DPRINTF(("ata: dev%d status %02x, signature %02x %02x %02x %02x %02x\n", devinfo - atad_devinfo,
	    SPD_REG16(ATA_R_ALT_STATUS) & 0xff, nsector, sector, lcyl, hcyl, select));
	if (nsector != 1 || sector != 1) {
		return;
	}
	devinfo->exists = 1;
	if (lcyl == ATA_SIG_LCYL && hcyl == ATA_SIG_HCYL) {
		devinfo->has_packet = ATA_DEVICE_DISK;
	}
	if (lcyl == ATAPI_SIG_LCYL && hcyl == ATAPI_SIG_HCYL) {
		devinfo->has_packet = ATA_DEVICE_ATAPI;
	}
}

static int ata_init_devices(ata_devinfo_t *devinfo)
{
	int res;
	int i;

	if ((res = sceAtaSoftReset()) != 0) {
		DPRINTF(("ata: soft reset %d, status %02x\n", res, SPD_REG16(ATA_R_ALT_STATUS) & 0xff));
		return res;
	}
	ata_device_probe(&devinfo[0]);
	if (!devinfo[0].exists) {
		printf("ATA: error: there is no device0\n");
		devinfo[1].exists = 0;
		return 0;
	}
	if ((res = ata_device_select(1)) != 0) {
		DPRINTF(("ata: dev1 select %d, status %02x\n", res, SPD_REG16(ATA_R_ALT_STATUS) & 0xff));
		return res;
	}
	if (!(SPD_REG16(ATA_R_ALT_STATUS) & 0xff)) {    /* no device 1: its status reads 0 */
		devinfo[1].exists = 0;
		DPRINTF(("ata: dev1 status 00, none\n"));
	} else {
		ata_device_probe(&devinfo[1]);
	}

	for (i = 0; i < ATA_MAX_DEVICES; i++) {
		if (!devinfo[i].exists) {
			continue;
		}
		if (devinfo[i].has_packet == ATA_DEVICE_DISK) {
			devinfo[i].exists = !ata_device_identify(i, ata_param);
		}
		if (devinfo[i].has_packet == ATA_DEVICE_ATAPI) {
			devinfo[i].exists = !ata_device_pkt_identify(i, ata_param);
		}
		DPRINTF(("ata: dev%d type %d, identify %s\n", i, devinfo[i].has_packet,
		    devinfo[i].exists ? "done" : "failed"));
		if (!devinfo[i].exists || devinfo[i].has_packet != ATA_DEVICE_DISK) {
			continue;
		}
#if OSDBOOT_DEBUG
		{
			char model[ATA_ID_MODEL_LEN + 1];

			ata_get_ident_string(model, &ata_param[ATA_ID_MODEL], ATA_ID_MODEL_LEN);
			DPRINTF(("ata: dev%d %.32s\n", i, model));
			DPRINTF(("ata: id %04x %04x %04x %04x %04x %04x %04x\n", ata_param[ATA_ID_CONFIG],
			    ata_param[ATA_ID_CAPS], ata_param[ATA_ID_VALID], ata_param[ATA_ID_MWDMA],
			    ata_param[ATA_ID_PIO], ata_param[ATA_ID_UDMA], ata_param[ATA_ID_HWRESET]));
			DPRINTF(("ata: id %04x, security %04x\n", ata_param[ATA_ID_CMDSET2],
			    ata_param[ATA_ID_SECURITY_STATUS]));
		}
#endif
		devinfo[i].total_sectors = ata_param[ATA_ID_SECTOTAL_HI] << 16 | ata_param[ATA_ID_SECTOTAL_LO];
		devinfo[i].security_status = ata_param[ATA_ID_SECURITY_STATUS];
		if (!ata_no_ext && (ata_param[ATA_ID_CMDSET2] & ATA_CMDSET2_VALID_MASK) == ATA_CMDSET2_VALID
		    && (ata_param[ATA_ID_CMDSET2] & ATA_CMDSET2_LBA48)) {
			ata_dma_ext[i] = 1;
			DPRINTF(("ata: dev%d 48-bit DMA commands\n", i));
		}
#if OSDBOOT_DEBUG
		res = ata_device_set_transfer_mode(i, ATA_XFER_MODE_UDMA, ATA_UDMA4);
		DPRINTF(("ata: dev%d UDMA4 %d\n", i, res));
		res = ata_device_smart_enable(i);
		DPRINTF(("ata: dev%d SMART %d\n", i, res));
		res = sceAtaIdle(i, 0xff);   /* standby after 21 min 15 s */
		DPRINTF(("ata: dev%d idle %d\n", i, res));
#else
		ata_device_set_transfer_mode(i, ATA_XFER_MODE_UDMA, ATA_UDMA4);
		ata_device_smart_enable(i);
		sceAtaIdle(i, 0xff);   /* standby after 21 min 15 s */
#endif
	}
	return 0;
}

ata_devinfo_t *sceAtaInit(int device)
{
	if (ata_devinfo_init) {
		return &atad_devinfo[device];
	}
	ata_devinfo_init = 1;    /* NOTE: bug: later calls skip initialization even after failure */
	if (ata_bus_reset()) {
		DPRINTF(("ata: init failed: bus reset\n"));
		return NULL;
	}
	if (ata_init_devices(atad_devinfo)) {
		DPRINTF(("ata: init failed: devices\n"));
		return NULL;
	}
	return &atad_devinfo[device];
}

static int ata_create_event_flag(void)
{
	struct EventFlagParam param;

	param.attr = EA_SINGLE;
	param.initPattern = 0;
	return CreateEventFlag(&param);
}

int start(int argc, char *argv[])
{
	DPRINTF(("ata: SPEED %04x %04x, reg 20 %04x\n", SPD_REG16(SPD_R_REV_3), SPD_REG16(SPD_R_REV_8),
	    SPD_REG16(SPD_R_20)));
	if (!(SPD_REG16(SPD_R_REV_3) & SPD_CAPS_ATA) || !(SPD_REG16(SPD_R_REV_8) & SPD_REV8_HDD)) {
		printf("ATA: error: there is no hdd\n");
		return NO_RESIDENT_END;
	}
	/* Sony's SPEED in the expansion bay reads register 0x20 as 1, as in DEV9. */
	ata_third_party =
	    (*(volatile u_short *)DEV9_R_REV & DEV9_REV_TYPE_MASK) == DEV9_REV_CXD9611 && SPD_REG16(SPD_R_20) != 1;
	/* a third-party adapter may set any bit of the capabilities */
	ata_no_ext = !ata_third_party && (SPD_REG16(SPD_R_REV_3) & SPD_CAPS_DVR);
	ata_pio_mode(ATA_PIO0);
	SpdRegisterIntrHandler(SPD_INUM_ATA1, ata_intr_cb);
	SpdRegisterIntrHandler(SPD_INUM_ATA0, ata_intr_cb);
	if ((ata_evflg = ata_create_event_flag()) < 0) {
		return NO_RESIDENT_END;
	}
	if (RegisterLibraryEntries(&_exp_atad)) {
		return NO_RESIDENT_END;
	}
	return RESIDENT_END;
}

void shutdown(void)
{}
