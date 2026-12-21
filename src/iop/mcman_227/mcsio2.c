/*
 * The commands of a PS2 memory card over SIO2. Each queued command and
 * its reply occupy the same slot in the send and receive buffers.
 */

#include <sysclib.h>
#include <stdio.h>
#include <secrman.h>
#include "mcman_internal.h"

/* the buffers of the packet: a command and its reply each take MC_CMDSIZE bytes */
#define MC_CMDSIZE      0x90
#define MC_MAXCMDS      11
#define MC_TRANSFER_TRIES   5
#define MC_ERASE_TRIES      5
#define MC_ERASE_POLLS      100

/* a normal transfer, the command and its reply both by DMA */
#define MC_DMA_TRANSFER     (SIO2_TR_NORMAL << 6 | SIO2_RX_DMA | SIO2_TX_DMA)

/* the bytes of a card's reply */
#define MC_READY        0x55
#define MC_BUSY         0x66

/* mcman_correctdata results */
#define MC_ECC_OK            0
#define MC_ECC_CORRECTED    (-1)
#define MC_ECC_PARITY       (-2)
#define MC_ECC_UNCORRECTABLE (-3)

/* Status bytes for a page address and the final command of a four-chunk read. */
#define MC_READ_CHUNKS      4
#define MC_CHUNK_DATA(i)    (MC_CMDSIZE + 4 + (i) * MC_CMDSIZE)
#define MC_SHORT_STATUS     3
#define MC_PARAM_STATUS     4
#define MC_ADDRESS_STATUS   8
#define MC_READ_END_STATUS  ((MC_READ_CHUNKS + 2) * MC_CMDSIZE + MC_SHORT_STATUS) /* includes the ECC command */
#define MC_FAST_END_STATUS  ((MC_READ_CHUNKS + 1) * MC_CMDSIZE + MC_SHORT_STATUS)

/* the timeout of the ports, while a page is read and otherwise */
#define MC_ACK_SLOW     0x7fff
#define MC_ACK_NORMAL   0xffff

sio2_transfer_data_t mcman_sio2param;

static u_char mcman_wdmabufs[MC_MAXCMDS * MC_CMDSIZE];
static u_char mcman_rdmabufs[MC_MAXCMDS * MC_CMDSIZE];

/* the command bytes, and the bytes each one sends */
static struct {
	u_char cmd;
	u_char size;
} mcman_cmdtable[MC_CMD_RESETAUTH + 1] = {
	{ 0x11, 0x04 },     /* MC_CMD_PROBE */
	{ 0x12, 0x04 },     /* MC_CMD_ERASE_END */
	{ 0x21, 0x09 },     /* MC_CMD_ERASE */
	{ 0x22, 0x09 },     /* MC_CMD_WRITE */
	{ 0x23, 0x09 },     /* MC_CMD_READ */
	{ 0x24, 0x86 },     /* MC_CMD_24 */
	{ 0x25, 0x04 },     /* MC_CMD_25 */
	{ 0x26, 0x0d },     /* MC_CMD_GETSPEC */
	{ 0x27, 0x05 },     /* MC_CMD_SETTERM */
	{ 0x28, 0x05 },     /* MC_CMD_GETTERM */
	{ 0x42, MC_CHUNKSIZE + 6 }, /* MC_CMD_WRITEDATA */
	{ 0x43, MC_CHUNKSIZE + 6 }, /* MC_CMD_READDATA */
	{ 0x81, 0x04 },     /* MC_CMD_RW_END */
	{ 0x82, 0x04 },     /* MC_CMD_ERASE_BLOCK */
	{ 0x42, 0x06 },     /* MC_CMD_WRITEECC */
	{ 0x43, 0x06 },     /* MC_CMD_READECC */
	{ 0xbf, 0x05 },     /* MC_CMD_SETSPEED */
	{ 0xf3, 0x05 },     /* MC_CMD_RESETAUTH */
};

static int mcman_sio2version = 1;

/* the parity of each byte value, for the ECC of the pages */
/* clang-format off */
static u_char mcman_xortable[256] = {
	0x00, 0x87, 0x96, 0x11, 0xa5, 0x22, 0x33, 0xb4,
	0xb4, 0x33, 0x22, 0xa5, 0x11, 0x96, 0x87, 0x00,
	0xc3, 0x44, 0x55, 0xd2, 0x66, 0xe1, 0xf0, 0x77,
	0x77, 0xf0, 0xe1, 0x66, 0xd2, 0x55, 0x44, 0xc3,
	0xd2, 0x55, 0x44, 0xc3, 0x77, 0xf0, 0xe1, 0x66,
	0x66, 0xe1, 0xf0, 0x77, 0xc3, 0x44, 0x55, 0xd2,
	0x11, 0x96, 0x87, 0x00, 0xb4, 0x33, 0x22, 0xa5,
	0xa5, 0x22, 0x33, 0xb4, 0x00, 0x87, 0x96, 0x11,
	0xe1, 0x66, 0x77, 0xf0, 0x44, 0xc3, 0xd2, 0x55,
	0x55, 0xd2, 0xc3, 0x44, 0xf0, 0x77, 0x66, 0xe1,
	0x22, 0xa5, 0xb4, 0x33, 0x87, 0x00, 0x11, 0x96,
	0x96, 0x11, 0x00, 0x87, 0x33, 0xb4, 0xa5, 0x22,
	0x33, 0xb4, 0xa5, 0x22, 0x96, 0x11, 0x00, 0x87,
	0x87, 0x00, 0x11, 0x96, 0x22, 0xa5, 0xb4, 0x33,
	0xf0, 0x77, 0x66, 0xe1, 0x55, 0xd2, 0xc3, 0x44,
	0x44, 0xc3, 0xd2, 0x55, 0xe1, 0x66, 0x77, 0xf0,
	0xf0, 0x77, 0x66, 0xe1, 0x55, 0xd2, 0xc3, 0x44,
	0x44, 0xc3, 0xd2, 0x55, 0xe1, 0x66, 0x77, 0xf0,
	0x33, 0xb4, 0xa5, 0x22, 0x96, 0x11, 0x00, 0x87,
	0x87, 0x00, 0x11, 0x96, 0x22, 0xa5, 0xb4, 0x33,
	0x22, 0xa5, 0xb4, 0x33, 0x87, 0x00, 0x11, 0x96,
	0x96, 0x11, 0x00, 0x87, 0x33, 0xb4, 0xa5, 0x22,
	0xe1, 0x66, 0x77, 0xf0, 0x44, 0xc3, 0xd2, 0x55,
	0x55, 0xd2, 0xc3, 0x44, 0xf0, 0x77, 0x66, 0xe1,
	0x11, 0x96, 0x87, 0x00, 0xb4, 0x33, 0x22, 0xa5,
	0xa5, 0x22, 0x33, 0xb4, 0x00, 0x87, 0x96, 0x11,
	0xd2, 0x55, 0x44, 0xc3, 0x77, 0xf0, 0xe1, 0x66,
	0x66, 0xe1, 0xf0, 0x77, 0xc3, 0x44, 0x55, 0xd2,
	0xc3, 0x44, 0x55, 0xd2, 0x66, 0xe1, 0xf0, 0x77,
	0x77, 0xf0, 0xe1, 0x66, 0xd2, 0x55, 0x44, 0xc3,
	0x00, 0x87, 0x96, 0x11, 0xa5, 0x22, 0x33, 0xb4,
	0xb4, 0x33, 0x22, 0xa5, 0x11, 0x96, 0x87, 0x00,
};
/* clang-format on */

static int secrman_mc_command(int port, int slot, sio2_transfer_data_t *sio2data);
static int mcman_getcnum(int port, int slot);

int McGetSio2Version(void)
{
	return mcman_sio2version;
}

/* takes SIO2 for the memory cards, with the card of the slot selected */
void mcman_sio2transfer_init(int port, int slot)
{
	int port_ctrl[2 * SIO2_NPORTS];

	port_ctrl[0] = -1;
	port_ctrl[1] = -1;
	port_ctrl[2] = -1;
	port_ctrl[3] = -1;
	port_ctrl[MC_SIO2_PORT(port)] = slot;

	sio2_mc_transfer_init();
	sio2_mtap_change_slot(port_ctrl);
}

void mcman_sio2transfer_reset(void)
{
	sio2_transfer_reset();
}

void mcman_initPS2com(void)
{
	union sio2_port_ctrl1 *ctrl1;
	union sio2_port_ctrl2 *ctrl2;
	int i;

	mcman_wmemset(&mcman_sio2param, sizeof(mcman_sio2param), 0);

	/* the memory card ports */
	for (i = MC_FIRST_PORT; i < SIO2_NPORTS; i++) {
		ctrl1 = &mcman_sio2param.port_ctrl1[i];
		ctrl2 = &mcman_sio2param.port_ctrl2[i];
		ctrl1->f.att_low_per = SIO2_ATT_PERIOD;
		ctrl1->f.att_min_high_per = 4;
		ctrl1->f.baud0_div = 2;
		ctrl1->f.baud1_div = SIO2_BAUD1_DIV;
		ctrl2->f.inter_byte_per = 5;
		ctrl2->f.ack_timeout_per = MC_ACK_NORMAL;
		ctrl2->f.mode = 0;
	}

	mcman_sio2param.in_dma.addr = mcman_wdmabufs;
	mcman_sio2param.out_dma.addr = mcman_rdmabufs;
	mcman_sio2param.in_dma.size = mcman_sio2param.out_dma.size = MC_CMDSIZE / 4;

	SecrSetMcCommandHandler(secrman_mc_command);
	SecrSetMcDevIDHandler(mcman_getcnum);
}

void mcman_deinitPS2com(void)
{
	SecrSetMcCommandHandler(NULL);
	SecrSetMcDevIDHandler(NULL);
}

/*
 * Queues a command: MC_CMD_CLEAR empties the packet and MC_CMD_END closes it.
 * arg is the value the command sends, or the buffer of its data.
 */
void mcman_sio2packet_add(int port, int slot, int cmd, u_int arg)
{
	int count;
	union sio2_regdata *reg;
	u_char *p;
	int size;

	if (cmd == MC_CMD_CLEAR) {
		mcman_sio2param.in_dma.count = 0;
		return;
	}

	count = mcman_sio2param.in_dma.count;
	if (count >= MC_MAXCMDS)
		return;

	if (cmd == MC_CMD_END) {
		mcman_sio2param.regdata[count].word = 0;
		mcman_sio2param.out_dma.count = mcman_sio2param.in_dma.count;
		return;
	}

	mcman_sio2param.in_dma.count = count + 1;

	reg = &mcman_sio2param.regdata[count];
	reg->word = SIO2_PORT_NR(MC_SIO2_PORT(port)) | MC_DMA_TRANSFER;
	reg->word = reg->word | SIO2_RX_SIZE(mcman_cmdtable[cmd].size) | SIO2_TX_SIZE(mcman_cmdtable[cmd].size);

	p = &mcman_wdmabufs[count * MC_CMDSIZE];
	p[0] = MC_DEVICE_ID;
	p[1] = mcman_cmdtable[cmd].cmd;

	switch (cmd) {
	case MC_CMD_ERASE:
	case MC_CMD_WRITE:
	case MC_CMD_READ:
		p[2] = arg;
		p[3] = arg >> 8;
		p[4] = arg >> 16;
		p[5] = arg >> 24;
		p[6] = mcman_calcEDC(&p[2], 4);
		break;
	case MC_CMD_READDATA:
		p[2] = MC_CHUNKSIZE;
		break;
	case MC_CMD_WRITEDATA:
		p[2] = MC_CHUNKSIZE;
		memcpy(&p[3], (void *)arg, MC_CHUNKSIZE);
		p[3 + MC_CHUNKSIZE] = mcman_calcEDC((void *)arg, MC_CHUNKSIZE);
		break;
	case MC_CMD_WRITEECC:
		p[2] = mcman_sparesize(port, slot);
		memcpy(&p[3], (void *)arg, p[2]);
		p[3 + p[2]] = mcman_calcEDC((void *)arg, p[2]);
		size = mcman_cmdtable[cmd].size + p[2];
		reg->f.rx_size = size;
		reg->f.tx_size = size;
		break;
	case MC_CMD_READECC:
		p[2] = mcman_sparesize(port, slot);
		size = mcman_cmdtable[cmd].size + p[2];
		reg->f.rx_size = size;
		reg->f.tx_size = size;
		break;
	case MC_CMD_SETTERM:
		p[2] = MC_READY;
		break;
	case MC_CMD_ERASE_END:
		p[2] = 0;
		break;
	case MC_CMD_24:
	case MC_CMD_SETSPEED:
		p[2] = arg;
		break;
	}
}

#define MC_TRANSFER(port, slot) { \
    mcman_sio2transfer_init((port), (slot)); \
    sio2_transfer(&mcman_sio2param); \
    mcman_sio2transfer_reset(); \
}

/* sends the probe until the card is ready: 0, or -1 when it does not answer */
int mcman_cardchanged(int port, int slot)
{
	int retries;

	mcman_sio2packet_add(port, slot, MC_CMD_CLEAR, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_PROBE, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_END, 0);

	for (retries = 0; retries < MC_TRANSFER_TRIES; retries++) {
		MC_TRANSFER(port, slot);

		if (MC_STAT_OK(mcman_sio2param.stat6c) && mcman_rdmabufs[MC_SHORT_STATUS] == MC_READY)
			return sceMcResSucceed;
	}
	return sceMcResChangedCard;
}

/*
 * Erases a block. With pagebuf and eccbuf, the ECC of the pages in pagebuf
 * is left in eccbuf, three bytes for each 128 bytes of a page.
 */
int McEraseBlock(int port, int slot, int block, void **pagebuf, void *eccbuf)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	int i, page;
	u_char *p_ecc;

	mcman_sio2packet_add(port, slot, MC_CMD_CLEAR, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_ERASE, block * mcdi->blocksize);
	mcman_sio2packet_add(port, slot, MC_CMD_ERASE_BLOCK, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_END, 0);

	for (i = 0; i < MC_ERASE_TRIES; i++) {
		MC_TRANSFER(port, slot);

		if (MC_STAT_OK(mcman_sio2param.stat6c) && mcman_rdmabufs[MC_ADDRESS_STATUS] == MC_READY
		    && mcman_rdmabufs[MC_CMDSIZE + MC_SHORT_STATUS] == mcman_rdmabufs[MC_ADDRESS_STATUS])
			break;
	}
	if (i >= MC_ERASE_TRIES)
		return sceMcResChangedCard;

	if (pagebuf && eccbuf) {
		mcman_wmemset(eccbuf, MC_MAX_SPARE_SIZE, 0);

		for (page = 0; page < mcdi->blocksize; page++) {
			p_ecc = (u_char *)eccbuf + MC_SPARE_SIZE(page * mcdi->pagesize);
			for (i = 0; i < mcdi->pagesize; i += MC_CHUNKSIZE, p_ecc += MC_ECC_BYTES_PER_CHUNK) {
				if (pagebuf[page])
					McDataChecksum((u_char *)pagebuf[page] + i, p_ecc);
			}
		}
	}

	mcman_sio2packet_add(port, slot, MC_CMD_CLEAR, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_ERASE_END, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_END, 0);

	for (i = 0; i < MC_ERASE_POLLS; i++) {
		MC_TRANSFER(port, slot);

		if (MC_STAT_OK(mcman_sio2param.stat6c) && mcman_rdmabufs[MC_SHORT_STATUS] == MC_READY)
			return sceMcResSucceed;
	}

	if (mcman_rdmabufs[MC_SHORT_STATUS] == MC_BUSY)
		return sceMcResFailReplace;
	return sceMcResNoFormat;
}

int McWritePage(int port, int slot, int page, void *pagebuf, void *eccbuf)
{
	int retries, index, size;

	size = mcman_devinfos[port][slot].pagesize;

	for (retries = 0; retries < MC_TRANSFER_TRIES; retries++) {
		if (retries)
			mcman_cardchanged(port, slot);

		mcman_sio2packet_add(port, slot, MC_CMD_CLEAR, 0);
		mcman_sio2packet_add(port, slot, MC_CMD_WRITE, page);
		for (index = 0; index < size; index += MC_CHUNKSIZE)
			mcman_sio2packet_add(port, slot, MC_CMD_WRITEDATA, (u_int)pagebuf + index);
		if (mcman_devinfos[port][slot].cardflags & CF_USE_ECC)
			mcman_sio2packet_add(port, slot, MC_CMD_WRITEECC, (u_int)eccbuf);
		mcman_sio2packet_add(port, slot, MC_CMD_END, 0);

		MC_TRANSFER(port, slot);

		if (!MC_STAT_OK(mcman_sio2param.stat6c) || mcman_rdmabufs[MC_ADDRESS_STATUS] != MC_READY)
			continue;

		for (index = 0; index < size / MC_CHUNKSIZE; index++) {
			if (mcman_rdmabufs[(index + 1) * MC_CMDSIZE + MC_CHUNKSIZE + 5] != MC_READY)
				break;
		}
		if (index < size / MC_CHUNKSIZE)
			continue;

		if (mcman_devinfos[port][slot].cardflags & CF_USE_ECC) {
			if (mcman_rdmabufs[mcman_sparesize(port, slot) + 5 + (index + 1) * MC_CMDSIZE] != MC_READY)
				continue;
		}

		mcman_sio2packet_add(port, slot, MC_CMD_CLEAR, 0);
		mcman_sio2packet_add(port, slot, MC_CMD_RW_END, 0);
		mcman_sio2packet_add(port, slot, MC_CMD_END, 0);

		MC_TRANSFER(port, slot);

		if (MC_STAT_OK(mcman_sio2param.stat6c) && mcman_rdmabufs[MC_SHORT_STATUS] == MC_READY)
			return sceMcResSucceed;
	}

	if (mcman_rdmabufs[MC_SHORT_STATUS] == MC_BUSY)
		return sceMcResFailReplace;
	return sceMcResNoFormat;
}

/* reads a page and its spare data, without correcting it */
int mcman_readpage(int port, int slot, int page, void *buf, void *eccbuf)
{
	int retries, index, count, r;

	count = mcman_devinfos[port][slot].pagesize / MC_CHUNKSIZE;

	for (retries = 0; retries < MC_TRANSFER_TRIES; retries++) {
		if (mcman_cardchanged(port, slot))
			continue;

		mcman_sio2packet_add(port, slot, MC_CMD_CLEAR, 0);
		mcman_sio2packet_add(port, slot, MC_CMD_READ, page);
		for (index = 0; index < count; index++)
			mcman_sio2packet_add(port, slot, MC_CMD_READDATA, 0);
		if (mcman_devinfos[port][slot].cardflags & CF_USE_ECC)
			mcman_sio2packet_add(port, slot, MC_CMD_READECC, 0);
		mcman_sio2packet_add(port, slot, MC_CMD_RW_END, 0);
		mcman_sio2packet_add(port, slot, MC_CMD_END, 0);

		mcman_sio2param.port_ctrl2[MC_SIO2_PORT(port)].f.ack_timeout_per = MC_ACK_SLOW;
		MC_TRANSFER(port, slot);
		mcman_sio2param.port_ctrl2[MC_SIO2_PORT(port)].f.ack_timeout_per = MC_ACK_NORMAL;

		if (!MC_STAT_OK(mcman_sio2param.stat6c) || mcman_rdmabufs[MC_ADDRESS_STATUS] != MC_READY
		    || mcman_rdmabufs[MC_READ_END_STATUS] != MC_READY) /* NOTE: bug: assumes four chunks and ECC */
			continue;

		for (index = 0; index < count; index++) {
			r = mcman_calcEDC(&mcman_rdmabufs[MC_CHUNK_DATA(index)], MC_CHUNKSIZE)
			    & 0xff;    /* redundant as written */
			if (r != mcman_rdmabufs[(index + 1) * MC_CMDSIZE + 4 + MC_CHUNKSIZE])
				break;
		}
		if (index < count)
			continue;

		for (index = 0; index < count; index++)
			memcpy((u_char *)buf + index * MC_CHUNKSIZE, &mcman_rdmabufs[MC_CHUNK_DATA(index)],
			    MC_CHUNKSIZE);

		memcpy(eccbuf, &mcman_rdmabufs[MC_CHUNK_DATA(count)], mcman_sparesize(port, slot));
		break;
	}

	if (retries >= MC_TRANSFER_TRIES)
		return sceMcResChangedCard;
	return sceMcResSucceed;
}

/*
 * Reads a page and corrects it with its ECC; a read that cannot be corrected
 * is tried again.
 */
int McReadPage(int port, int slot, int page, void *buf)
{
	u_char eccbuf[MC_MAX_SPARE_SIZE];
	int retries, index, count, r, ecres, erase_byte;

	count = mcman_devinfos[port][slot].pagesize / MC_CHUNKSIZE;
	ecres = MC_ECC_OK;
	erase_byte = (mcman_devinfos[port][slot].cardflags & CF_ERASE_ZEROES) ? 0 : 0xff;

	for (retries = 0; retries < MC_TRANSFER_TRIES; retries++) {
		if (mcman_readpage(port, slot, page, buf, eccbuf))
			continue;

		if (!(mcman_devinfos[port][slot].cardflags & CF_USE_ECC))
			break;

		/* an erased page has no ECC */
		if (eccbuf[mcman_sparesize(port, slot) - 1] == erase_byte)
			break;

		ecres = MC_ECC_OK;
		for (index = 0; index < count; index++) {
			r = mcman_correctdata((u_char *)buf + index * MC_CHUNKSIZE,
			    &eccbuf[index * MC_ECC_BYTES_PER_CHUNK]);
			if (r < ecres)
				ecres = r;
		}
		if (ecres == MC_ECC_OK)
			break;
		if (retries == MC_TRANSFER_TRIES - 1 && ecres >= MC_ECC_PARITY)
			break;
	}

	if (retries >= MC_TRANSFER_TRIES) {
		if (ecres != MC_ECC_OK)
			return sceMcResNoFormat;
		return sceMcResChangedCard;
	}
	return sceMcResSucceed;
}

int McGetCardSpec(int port, int slot, short *pagesize, short *blocksize, int *cardsize, u_char *flags)
{
	u_char *p;
	int retries, r;

	mcman_sio2packet_add(port, slot, MC_CMD_CLEAR, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_GETSPEC, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_END, 0);

	p = mcman_rdmabufs;
	for (retries = 0; retries < MC_TRANSFER_TRIES; retries++) {
		MC_TRANSFER(port, slot);

		if (MC_STAT_OK(mcman_sio2param.stat6c) && p[12] == MC_READY) {
			r = mcman_calcEDC(&p[3], 8) & 0xff;    /* redundant as written */
			if (p[11] == r)
				break;
		}
	}
	if (retries == MC_TRANSFER_TRIES)
		return sceMcResChangedCard;

	*pagesize = (p[4] << 8) + p[3];
	*blocksize = (p[6] << 8) + p[5];
	*cardsize = p[7] + (p[8] << 8) + (p[9] << 16) + (p[10] << 24);
	*flags = p[2];
	return sceMcResSucceed;
}

int mcman_resetauth(int port, int slot)
{
	mcman_sio2packet_add(port, slot, MC_CMD_CLEAR, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_RESETAUTH, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_END, 0);

	MC_TRANSFER(port, slot);

	if (!MC_STAT_OK(mcman_sio2param.stat6c))
		return sceMcResChangedCard;
	return sceMcResSucceed;
}

/* checks a card already authenticated */
int mcman_probePS2Card2(int port, int slot)
{
	int retries;

	for (retries = 0; retries < MC_TRANSFER_TRIES; retries++) {
		mcman_sio2packet_add(port, slot, MC_CMD_CLEAR, 0);
		mcman_sio2packet_add(port, slot, MC_CMD_GETTERM, 0);
		mcman_sio2packet_add(port, slot, MC_CMD_END, 0);

		MC_TRANSFER(port, slot);

		if (MC_STAT_OK(mcman_sio2param.stat6c) && mcman_rdmabufs[MC_PARAM_STATUS] != MC_BUSY)
			break;
	}
	if (retries == MC_TRANSFER_TRIES)
		return sceMcResFailDetect;

	if (mcman_rdmabufs[MC_SHORT_STATUS] == MC_READY) {
		if (McGetFormat(port, slot) > MC_FORMAT_UNKNOWN)
			return sceMcResSucceed;
		if (McGetFormat(port, slot) < MC_FORMAT_UNKNOWN)
			return sceMcResNoFormat;
	}
	return sceMcResFailDetect2;
}

/* authenticates a card and reads its superblock */
int mcman_probePS2Card(int port, int slot)
{
	int retries, r;

	if (mcman_cardchanged(port, slot) == sceMcResSucceed && McGetFormat(port, slot) != MC_FORMAT_UNKNOWN)
		return sceMcResSucceed;

	if (mcman_resetauth(port, slot) != sceMcResSucceed)
		return sceMcResFailResetAuth;

	if (SecrAuthCard(port + MC_FIRST_PORT, slot, mcman_getcnum(port, slot)) == 0)
		return sceMcResFailAuth;

	for (retries = 0; retries < MC_TRANSFER_TRIES; retries++) {
		mcman_sio2packet_add(port, slot, MC_CMD_CLEAR, 0);
		mcman_sio2packet_add(port, slot, MC_CMD_GETTERM, 0);
		mcman_sio2packet_add(port, slot, MC_CMD_END, 0);

		MC_TRANSFER(port, slot);

		if (MC_STAT_OK(mcman_sio2param.stat6c) && mcman_rdmabufs[MC_PARAM_STATUS] != MC_BUSY)
			break;
	}
	if (retries == MC_TRANSFER_TRIES)
		return sceMcResFailDetect;

	mcman_clearcache(port, slot);

	mcman_sio2packet_add(port, slot, MC_CMD_CLEAR, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_SETTERM, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_END, 0);

	for (retries = 0; retries < MC_TRANSFER_TRIES; retries++) {
		MC_TRANSFER(port, slot);

		if (MC_STAT_OK(mcman_sio2param.stat6c) && mcman_rdmabufs[MC_PARAM_STATUS] == MC_READY)
			break;
	}
	if (retries == MC_TRANSFER_TRIES)
		return sceMcResFailDetect2;

	mcman_sio2packet_add(port, slot, MC_CMD_CLEAR, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_SETSPEED, MC_READY);
	mcman_sio2packet_add(port, slot, MC_CMD_END, 0);

	for (retries = 0; retries < MC_TRANSFER_TRIES; retries++) {
		MC_TRANSFER(port, slot);

		if (MC_STAT_OK(mcman_sio2param.stat6c) && mcman_rdmabufs[MC_PARAM_STATUS] == MC_READY)
			break;
	}
	if (retries == MC_TRANSFER_TRIES)
		return sceMcResFailSetSpeed;

	r = mcman_setdevinfos(port, slot);
	if (r == sceMcResSucceed)
		return sceMcResChangedCard;
	if (r == sceMcResNoFormat)
		mcman_devinfos[port][slot].cardform = r;
	return r;
}

/*
 * Reads a page with the bytes of the transfer closer together: 0 when the
 * card keeps up, -1 when it does not.
 */
int McTestFastRead(int port, int slot, int page)
{
	int i;

	mcman_cardchanged(port, slot);

	mcman_sio2packet_add(port, slot, MC_CMD_CLEAR, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_READ, page);
	for (i = 0; i < MC_READ_CHUNKS; i++)
		mcman_sio2packet_add(port, slot, MC_CMD_READDATA, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_RW_END, 0);
	mcman_sio2packet_add(port, slot, MC_CMD_END, 0);

	mcman_sio2param.port_ctrl2[MC_SIO2_PORT(port)].f.ack_timeout_per = MC_ACK_SLOW;
	mcman_sio2param.port_ctrl2[MC_SIO2_PORT(port)].f.inter_byte_per = 3;
	sio2_mc_transfer_init();
	sio2_transfer(&mcman_sio2param);
	sio2_transfer_reset();
	mcman_sio2param.port_ctrl2[MC_SIO2_PORT(port)].f.ack_timeout_per = MC_ACK_NORMAL;
	mcman_sio2param.port_ctrl2[MC_SIO2_PORT(port)].f.inter_byte_per = 5;

	if (!MC_STAT_OK(mcman_sio2param.stat6c) || mcman_rdmabufs[MC_ADDRESS_STATUS] != MC_READY
	    || mcman_rdmabufs[MC_FAST_END_STATUS] != MC_READY) {
		printf("r(%02x,%02x,%02x)", mcman_sio2param.stat6c >> 8, mcman_rdmabufs[MC_ADDRESS_STATUS],
		    mcman_rdmabufs[MC_FAST_END_STATUS]);
		return -1;
	}
	return 0;
}

/* the transfers SECRMAN makes to authenticate a card */
static int secrman_mc_command(int port, int slot, sio2_transfer_data_t *sio2data)
{
	int r;

	mcman_sio2transfer_init(port, slot);
	r = sio2_transfer(sio2data);
	mcman_sio2transfer_reset();
	return r;
}

/* the number SECRMAN knows the card of a slot by */
static int mcman_getcnum(int port, int slot)
{
	return ((port & 1) << 3) + slot;
}

/* the ECC of 128 bytes: the parity of their columns and of their lines */
void McDataChecksum(void *buf, void *ecc)
{
	u_char *p = buf;
	u_char *p_ecc;
	int i, column, line0, line1;
	int v;

	column = line0 = line1 = 0;
	for (i = 0; i < MC_CHUNKSIZE; i++) {
		v = mcman_xortable[*p++];
		column ^= v;
		if (v & 0x80) {
			line0 ^= ~i;
			line1 ^= i;
		}
	}

	p_ecc = ecc;
	p_ecc[0] = ~column & 0x77;
	p_ecc[1] = ~line0 & 0x7f;
	p_ecc[2] = ~line1 & 0x7f;
}

/*
 * Checks 128 bytes against their ECC: 0 when they agree, -1 when a bit was
 * wrong and is corrected, -2 when the ECC itself is wrong, -3 when the data
 * cannot be corrected.
 */
int mcman_correctdata(void *buf, void *ecc)
{
	u_char *p = ecc;
	u_char eccbuf[MC_ECC_BYTES_PER_CHUNK];
	int xor0, xor1, xor2, xor3, xor4;
	int bits, i;

	McDataChecksum(buf, eccbuf);

	xor1 = p[1] ^ eccbuf[1];
	xor2 = p[2] ^ eccbuf[2];
	xor3 = xor2 ^ xor1;
	xor0 = p[0] ^ eccbuf[0];
	xor4 = (xor0 & 0xf) ^ (xor0 >> 4);

	if (!xor2 && !xor1 && !xor0)
		return MC_ECC_OK;

	if (xor3 == 0x7f && xor4 == 0x7) {
		((u_char *)buf)[xor2] ^= 1 << (xor0 >> 4);
		return MC_ECC_CORRECTED;
	}

	bits = 0;
	for (i = 7; i >= 0; i--) {
		if (xor3 & 1)
			bits++;
		xor3 >>= 1;
	}
	for (i = 3; i >= 0; i--) {
		if (xor4 & 1)
			bits++;
		xor4 >>= 1;
	}
	if (bits == 1)
		return MC_ECC_PARITY;
	return MC_ECC_UNCORRECTABLE;
}
