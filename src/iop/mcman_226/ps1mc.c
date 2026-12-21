/*
 * PS1 cards and the PDA: their commands over SIO2, a frame of 128 bytes at a
 * time, and their file system, fifteen blocks of 8 KB listed in the
 * directory frames of block 0.
 */

#include <sysclib.h>
#include <thbase.h>
#include <thsemap.h>
#include <kerror.h>
#include "mcman_internal.h"

/* the frames of the card */
#define PS1_NFRAMES         1024

/* PS1 probe and format errors */
#define PS1_ERR_PROBE                  (-11)
#define PS1_ERR_POLL                   (-12)
#define PS1_ERR_DETECT                 (-13)
#define PS1_ERR_HEADER_READ            (-14)
#define PS1_ERR_STATUS                 (-15)
#define PS1_ERR_FORMAT                 (-41)
#define PS1_ERR_DIRECTORY_WRITE        (-42)
#define PS1_ERR_BAD_FRAME_LIST         (-43)
#define PS1_ERR_HEADER_WRITE           (-44)

/* the bytes of a command, and the size of the buffers */
#define PS1_CMD_READ        0x52
#define PS1_CMD_WRITE       0x57
#define PS1_CMD_PDA         0x58
#define PS1_WRITE_SIZE      (PS1_PAGESIZE + 10)
#define PS1_READ_SIZE       (PS1_PAGESIZE + 12)
#define PS1_PROBE_SIZE      3
#define PDA_PROBE_SIZE      5
#define PS1_TRANSFER_TRIES  5
#define PS1_BUFSIZE         0x90

/* the bytes a card answers with */
#define PS1_ACK1            0x5a
#define PS1_ACK2            0x5d
#define PS1_ACK_ADDR        0x5c
#define PS1_END_GOOD        0x47

/* the flag of a newly inserted card, cleared by a write */
#define PS1_FLAG_NEW        0x08

/* the list of replaced frames and their spares in block zero */
#define PS1_BADBLOCK_FRAME  (PS1_NBLOCKS + 1)
#define PS1_MAXBADBLOCKS    20
#define PS1_SPARE_FRAME     (PS1_BADBLOCK_FRAME + PS1_MAXBADBLOCKS)
#define PS1_LAST_FRAME      (PS1_BLOCKSIZE / PS1_PAGESIZE - 1)

/* reads and writes skip marked entries */
#define PS1_BADBLOCK_REPLACING  0x01000000

/* the pause after a command, in microseconds */
#define PS1_DELAY_READ      10000
#define PS1_DELAY_WRITE     20000
#define PS1_DELAY_PROBE     100

/* the attributes McGetDir gives a file */
#define PS1_FILE_MODE       (sceMcFileAttrExists | sceMcFileAttrPS1 | sceMcFile0400 | sceMcFileAttrFile \
                             | sceMcFileAttrExecutable | sceMcFileAttrWriteable | sceMcFileAttrReadable)

static int mcman_allocPS1block(int port, int slot, MC_FHANDLE *fh);

static sio2_transfer_data_t mcman_PS1PDApacket;
static u_char mcman_PS1PDAinbuf[PS1_BUFSIZE];
static u_char mcman_PS1PDAoutbuf[PS1_BUFSIZE];

static union {
	u_char bytes[PS1_PAGESIZE];
	u_int words[PS1_PAGESIZE / sizeof(u_int)];
	int bad_block;
	McFsEntryPS1 entry;
} mcman_PS1page;

/* taken for a command, given back by an alarm once the card is ready for the next */
static int mcman_PS1PDAsema;
static SysClock mcman_PS1PDAclock;

/*
 * The transfer of a command: to the port of the card, size bytes each way.
 * The queue is emptied before the transfer is put in it.
 */
#define PS1_SETUP_TRANSFER(card_port, size) (                           \
    mcman_PS1PDApacket.regdata[0].word = 0,                             \
    mcman_PS1PDApacket.regdata[1].word = 0,                             \
    mcman_PS1PDApacket.regdata[0].f.port = MC_SIO2_PORT(card_port),     \
    mcman_PS1PDApacket.regdata[0].f.type = SIO2_TR_NORMAL,              \
    mcman_PS1PDApacket.regdata[0].f.rx_size = (size),                   \
    mcman_PS1PDApacket.regdata[0].f.tx_size = (size),                   \
    mcman_PS1PDApacket.in_size = (size),                                \
    mcman_PS1PDApacket.out_size = (size))

static void mcman_sio2transfer_initPS1(int port, int slot)
{
	mcman_sio2transfer_init(port, slot);
	DelayThread(300);
}

void mcman_initPS1PDAcom(void)
{
	union sio2_port_ctrl1 *ctrl1;
	union sio2_port_ctrl2 *ctrl2;
	struct SemaParam sema;
	int i;

	memset(&mcman_PS1PDApacket, 0, sizeof(mcman_PS1PDApacket));

	for (i = 0; i < SIO2_NPORTS; i++) {
		ctrl1 = &mcman_PS1PDApacket.port_ctrl1[i];
		ctrl2 = &mcman_PS1PDApacket.port_ctrl2[i];
		ctrl1->f.att_low_per = SIO2_ATT_PERIOD;
		ctrl1->f.att_min_high_per = SIO2_ATT_PERIOD;
		ctrl1->f.baud0_div = SIO2_BAUD0_DIV;
		ctrl1->f.baud1_div = SIO2_BAUD1_DIV;
		ctrl2->f.inter_byte_per = 2;
		ctrl2->f.ack_timeout_per = 500;
		ctrl2->f.mode = 0;
	}

	mcman_PS1PDApacket.in = mcman_PS1PDAinbuf;
	mcman_PS1PDApacket.out = mcman_PS1PDAoutbuf;

	sema.attr = SA_THPRI;
	sema.initCount = 1;
	sema.maxCount = 1;
	sema.option = 0;
	mcman_PS1PDAsema = CreateSema(&sema);    /* NOTE: bug: ignores allocation failure */
}

int mcman_deinitPS1PDAcom(void)
{
	int r;

	r = DeleteSema(mcman_PS1PDAsema);
	return r == KE_OK || r == KE_UNKNOWN_SEMID;
}

static u_int mcman_PS1PDAalarm(void *arg)
{
	iSignalSema(mcman_PS1PDAsema);
	return 0;
}

#define PS1_TRANSFER(port, slot, delay) { \
    WaitSema(mcman_PS1PDAsema); \
    mcman_sio2transfer_initPS1(port, slot); \
    sio2_transfer(&mcman_PS1PDApacket); \
    mcman_sio2transfer_reset(); \
    /* the card takes the next command once the alarm gives the semaphore back */ \
    USec2SysClock((delay), &mcman_PS1PDAclock); \
    SetAlarm(&mcman_PS1PDAclock, mcman_PS1PDAalarm, NULL);    /* NOTE: bug: alarm failure holds the semaphore */ \
}

int McWritePS1PDACard(int port, int slot, int page, void *buf)
{
	int i;

	PS1_SETUP_TRANSFER(port, PS1_WRITE_SIZE);

	/* write a remapped frame to its spare */
	for (i = 0; i < PS1_MAXBADBLOCKS; i++) {
		if (mcman_devinfos[port][slot].bad_block_list[i] == page)
			page = PS1_SPARE_FRAME + i;
	}

	mcman_PS1PDAinbuf[0] = MC_DEVICE_ID;
	mcman_PS1PDAinbuf[1] = PS1_CMD_WRITE;
	mcman_PS1PDAinbuf[4] = page >> 8;
	mcman_PS1PDAinbuf[5] = page;
	for (i = 0; i < PS1_PAGESIZE; i++)
		mcman_PS1PDAinbuf[6 + i] = ((u_char *)buf)[i];
	mcman_PS1PDAinbuf[6 + PS1_PAGESIZE] = mcman_calcEDC(&mcman_PS1PDAinbuf[4], PS1_PAGESIZE + 2);

	for (i = 0; i < PS1_TRANSFER_TRIES; i++) {
		PS1_TRANSFER(port, slot, PS1_DELAY_WRITE);

		if (MC_STAT_OK(mcman_PS1PDApacket.stat6c) && mcman_PS1PDAoutbuf[2] == PS1_ACK1
		    && mcman_PS1PDAoutbuf[3] == PS1_ACK2 && mcman_PS1PDAoutbuf[PS1_WRITE_SIZE - 1] == PS1_END_GOOD)
			break;
	}
	if (i == PS1_TRANSFER_TRIES)
		return sceMcResNoEntry;

	if (mcman_PS1PDAoutbuf[1] == 0 || mcman_PS1PDAoutbuf[1] == PS1_FLAG_NEW)
		return sceMcResSucceed;
	return sceMcResFailReplace;
}

int McReadPS1PDACard(int port, int slot, int page, void *buf)
{
	int i;

	PS1_SETUP_TRANSFER(port, PS1_READ_SIZE);

	for (i = 0; i < PS1_MAXBADBLOCKS; i++) {
		if (mcman_devinfos[port][slot].bad_block_list[i] == page)
			page = PS1_SPARE_FRAME + i;
	}

	mcman_PS1PDAinbuf[0] = MC_DEVICE_ID;
	mcman_PS1PDAinbuf[1] = PS1_CMD_READ;
	mcman_PS1PDAinbuf[4] = page >> 8;
	mcman_PS1PDAinbuf[5] = page;

	for (i = 0; i < PS1_TRANSFER_TRIES; i++) {
		PS1_TRANSFER(port, slot, PS1_DELAY_READ);

		if (MC_STAT_OK(mcman_PS1PDApacket.stat6c) && mcman_PS1PDAoutbuf[2] == PS1_ACK1
		    && mcman_PS1PDAoutbuf[3] == PS1_ACK2 && mcman_PS1PDAoutbuf[4] == 0
		    && mcman_PS1PDAoutbuf[6] == PS1_ACK_ADDR && mcman_PS1PDAoutbuf[7] == PS1_ACK2
		    && mcman_PS1PDAoutbuf[PS1_READ_SIZE - 1] == PS1_END_GOOD
		    && mcman_PS1PDAoutbuf[PS1_READ_SIZE - 2]
		        == (u_char)mcman_calcEDC(&mcman_PS1PDAoutbuf[8], PS1_PAGESIZE + 2))
			break;
	}
	if (i == PS1_TRANSFER_TRIES)
		return sceMcResNoEntry;

	for (i = 0; i < PS1_PAGESIZE; i++)
		((u_char *)buf)[i] = mcman_PS1PDAoutbuf[10 + i];

	if (mcman_PS1PDAoutbuf[1] == 0 || mcman_PS1PDAoutbuf[1] == PS1_FLAG_NEW)
		return sceMcResSucceed;
	return sceMcResDeniedPermit;
}

int mcman_probePS1Card2(int port, int slot)
{
	int retries;

	PS1_SETUP_TRANSFER(port, PS1_PROBE_SIZE);
	mcman_PS1PDAinbuf[0] = MC_DEVICE_ID;
	mcman_PS1PDAinbuf[1] = PS1_CMD_READ;

	for (retries = 0; retries < PS1_TRANSFER_TRIES; retries++) {
		PS1_TRANSFER(port, slot, PS1_DELAY_PROBE);

		if (MC_STAT_OK(mcman_PS1PDApacket.stat6c) && mcman_PS1PDAoutbuf[2] == PS1_ACK1)
			break;
	}
	if (retries == PS1_TRANSFER_TRIES)
		return PS1_ERR_POLL;

	if (mcman_PS1PDAoutbuf[1] == 0) {
		if (mcman_devinfos[port][slot].cardform > MC_FORMAT_UNKNOWN)
			return sceMcResSucceed;
		if (mcman_devinfos[port][slot].cardform < MC_FORMAT_UNKNOWN)
			return sceMcResNoFormat;
	} else if (mcman_PS1PDAoutbuf[1] != PS1_FLAG_NEW) {
		return PS1_PROBE_BAD_STATUS;
	}
	return PS1_ERR_DETECT;
}

int mcman_probePS1Card(int port, int slot)
{
	int i, r;
	u_int *frame;

	PS1_SETUP_TRANSFER(port, PS1_PROBE_SIZE);
	mcman_PS1PDAinbuf[0] = MC_DEVICE_ID;
	mcman_PS1PDAinbuf[1] = PS1_CMD_READ;

	for (i = 0; i < PS1_TRANSFER_TRIES; i++) {
		PS1_TRANSFER(port, slot, PS1_DELAY_PROBE);

		if (MC_STAT_OK(mcman_PS1PDApacket.stat6c) && mcman_PS1PDAoutbuf[2] == PS1_ACK1)
			break;
	}
	if (i == PS1_TRANSFER_TRIES)
		return PS1_ERR_PROBE;

	if (mcman_PS1PDAoutbuf[1] == 0) {
		if (mcman_devinfos[port][slot].cardform != MC_FORMAT_UNKNOWN)
			return sceMcResSucceed;
	} else if (mcman_PS1PDAoutbuf[1] != PS1_FLAG_NEW) {
		return PS1_ERR_STATUS;
	}

	/* a card inserted: writing the last frame of block zero clears its flag */
	mcman_clearcache(port, slot);

	frame = (u_int *)mcman_PS1PDAoutbuf;
	for (i = PS1_PAGESIZE / sizeof(u_int) - 1; i >= 0; i--)
		frame[i] = 0;

	if (McWritePS1PDACard(port, slot, PS1_LAST_FRAME, mcman_PS1PDAoutbuf) < 0)
		return PS1_ERR_DETECT;

	r = mcman_setPS1devinfos(port, slot);
	if (r == sceMcResSucceed)
		return sceMcResChangedCard;
	if (r == sceMcResNoFormat)
		mcman_devinfos[port][slot].cardform = r;
	return r;
}

int mcman_probePDACard(int port, int slot)
{
	int retries;

	PS1_SETUP_TRANSFER(port, PDA_PROBE_SIZE);
	mcman_PS1PDAinbuf[0] = MC_DEVICE_ID;
	mcman_PS1PDAinbuf[1] = PS1_CMD_PDA;

	for (retries = 0; retries < PS1_TRANSFER_TRIES; retries++) {
		mcman_sio2transfer_initPS1(port, slot);
		sio2_transfer(&mcman_PS1PDApacket);
		mcman_sio2transfer_reset();

		if (MC_STAT_OK(mcman_PS1PDApacket.stat6c))
			break;
	}
	if (retries == PS1_TRANSFER_TRIES)
		return PS1_ERR_PROBE;
	return sceMcResSucceed;
}

int mcman_setPS1devinfos(int port, int slot)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	int i, r;

	memset(mcdi, 0, sizeof(MCDevInfo));
	memset(mcdi->bad_block_list, -1, sizeof(mcdi->bad_block_list));

	mcdi->pagesize = PS1_PAGESIZE;
	mcdi->blocksize = PS1_PAGESIZE;
	mcdi->pages_per_cluster = PS1_BLOCKSIZE / PS1_PAGESIZE;
	mcdi->unused = MC_SUPERBLOCK_RESERVED;
	mcdi->cluster_size = PS1_BLOCKSIZE;
	mcdi->FATentries_per_cluster = PS1_BLOCKSIZE / sizeof(int);
	mcdi->clusters_per_card = PS1_NBLOCKS + 1; /* block zero holds the directory */
	mcdi->cardtype = sceMcTypePS1;
	mcdi->clusters_per_block = 0;
	mcdi->cardform = MC_FORMAT_UNKNOWN;
	mcdi->freeclusters = -1;

	if (McReadPS1PDACard(port, slot, 0, mcman_PS1page.bytes) < 0)
		return PS1_ERR_HEADER_READ;
	if (mcman_PS1PDAoutbuf[1] != 0)
		return PS1_ERR_STATUS;

	if (mcman_PS1page.bytes[0] != 'M')
		return sceMcResNoFormat;
	if (mcman_PS1page.bytes[1] != 'C')
		return sceMcResNoFormat;

	for (i = 0; i < PS1_MAXBADBLOCKS; i++) {
		if (McReadPS1PDACard(port, slot, PS1_BADBLOCK_FRAME + i, mcman_PS1page.bytes) != sceMcResSucceed)
			return PS1_ERR_BAD_FRAME_LIST;
		if (mcman_PS1page.bytes[PS1_PAGESIZE - 1]
		    == (u_char)mcman_calcEDC(mcman_PS1page.bytes, PS1_PAGESIZE - 1))
			mcdi->bad_block_list[i] = mcman_PS1page.bad_block;
	}

	r = mcman_cachePS1dirs(port, slot);
	if (r != sceMcResSucceed)
		return r;

	mcdi->cardform = MC_FORMATTED;
	return sceMcResSucceed;
}

/* the frame of entry i is frame i + 1 of block 0: its bit in the write flags of its cluster */
#define PS1_FRAMES_PER_CLUSTER (MCMAN_CLUSTERSIZE / PS1_PAGESIZE)
#define PS1_SECOND_DIR_INDEX   (PS1_FRAMES_PER_CLUSTER - 1)
#define PS1_FRAMEBIT(i)        (1 << (((i) + 1) % PS1_FRAMES_PER_CLUSTER))

int mcman_format1(int port, int slot)
{
	MCDevInfo *mcdi;
	McFsEntryPS1 *fse;
	int i, r;

	mcman_invhandles(port, slot);
	mcdi = &mcman_devinfos[port][slot];

	/* test through the last spare frame */
	for (i = 0; i < PS1_SPARE_FRAME + PS1_MAXBADBLOCKS; i++) {
		r = mcman_PS1pagetest(port, slot, i);
		if (r == 0)
			return sceMcResNoFormat;
		if (r != 1)
			return PS1_ERR_FORMAT;
	}

	/* all the blocks free */
	fse = &mcman_PS1page.entry;
	memset(fse, 0, PS1_PAGESIZE);
	fse->mode = PS1_MODE_FREE;
	fse->linked_block = -1;
	fse->edc = mcman_calcEDC(fse, PS1_PAGESIZE - 1);
	for (i = 0; i < PS1_NBLOCKS; i++) {
		if (McWritePS1PDACard(port, slot, i + 1, fse) != sceMcResSucceed)
			return PS1_ERR_DIRECTORY_WRITE;
	}

	/* the list of the frames replaced */
	memset(mcman_PS1page.bytes, 0, PS1_PAGESIZE);
	for (i = 0; i < PS1_MAXBADBLOCKS; i++) {
		mcman_PS1page.bad_block = mcdi->bad_block_list[i];
		mcman_PS1page.bytes[PS1_PAGESIZE - 1] = mcman_calcEDC(mcman_PS1page.bytes, PS1_PAGESIZE - 1);
		if (McWritePS1PDACard(port, slot, PS1_BADBLOCK_FRAME + i, mcman_PS1page.bytes) != sceMcResSucceed)
			return PS1_ERR_BAD_FRAME_LIST;
	}

	/* the header frame last */
	mcman_wmemset(mcman_PS1page.bytes, PS1_PAGESIZE, 0);
	mcman_PS1page.bytes[0] = 'M';
	mcman_PS1page.bytes[1] = 'C';
	mcman_PS1page.bytes[PS1_PAGESIZE - 1] = 'M' ^ 'C';
	if (McWritePS1PDACard(port, slot, 0, mcman_PS1page.bytes) != sceMcResSucceed)
		return PS1_ERR_HEADER_WRITE;

	mcdi->cardform = MC_FORMATTED;
	mcdi->freeclusters = -1;
	return sceMcResSucceed;
}

int mcman_open1(int port, int slot, const u_char *filename, int flags)
{
	MC_FHANDLE *fh;
	McFsEntryPS1 *fse;
	McCacheEntry *mce;
	int fd, i, j, r, entry, cluster, mode;

	if (flags & sceMcFileCreateFile)
		flags |= sceMcFileAttrWriteable;

	for (fd = 0; fd < MCMAN_MAXFD; fd++) {
		if (mcman_fdtable[fd].status == 0)
			break;
	}
	if (fd == MCMAN_MAXFD)
		return sceMcResUpLimitHandle;

	fh = &mcman_fdtable[fd];
	mcman_wmemset(fh, sizeof(MC_FHANDLE), 0);
	fh->port = port;
	fh->slot = slot;

	if (*filename == '/')
		filename++;

	/* the directory */
	if (*filename == 0 || (*filename == '.' && filename[1] == 0)) {
		fh->filesize = PS1_NBLOCKS;
		fh->drdflag = 1;
		fh->status = 1;
		return fd;
	}

	entry = mcman_getPS1direntry(port, slot, filename, &fse, 1);
	if ((fse->mode & PS1_MODE_MASK) == PS1_MODE_FREE)    /* NOTE: bug: fse may be unset on error */
		entry = sceMcResNoEntry;

	fh->freeclink = entry;
	if (entry >= 0) {
		if (fse->has_metadata)    /* redundant as written */
			fh->filesize = fse->byte_size;
		else
			fh->filesize = fse->length;
	} else {
		fh->filesize = 0;
	}

	fh->rdflag = flags & sceMcFileAttrReadable;
	fh->wrflag = flags & sceMcFileAttrWriteable;
	fh->unknown1 = 0;

	if (!(flags & sceMcFileCreateFile)) {
		if (entry < 0)
			return sceMcResNoEntry;
		fh->status = 1;
		return fd;
	}

	/* a file is created over one of the same name, unless that is open for writing */
	if (flags & sceMcFileAttrWriteable) {
		for (j = 0; j < MCMAN_MAXFD; j++) {
			if (mcman_fdtable[j].status && mcman_fdtable[j].port == port && mcman_fdtable[j].slot == slot
			    && mcman_fdtable[j].freeclink == entry && mcman_fdtable[j].wrflag)
				return sceMcResDeniedPermit;
		}
	}

	if (entry >= 0) {
		r = mcman_clearPS1direntry(port, slot, entry, 0);
		if (r != sceMcResSucceed)
			return r;
	}

	/* the first free block; the entries of the free blocks are cleared */
	cluster = -1;
	for (i = 0; i < PS1_NBLOCKS; i++) {
		r = mcman_readdirentryPS1(port, slot, i, &fse);
		if (r != sceMcResSucceed)
			return r;

		mode = fse->mode & PS1_MODE_MASK;
		if (mode != PS1_MODE_FREE)
			continue;
		if (cluster < 0)
			cluster = i;
		if (fse->mode == mode)
			continue;

		mcman_wmemset(fse, sizeof(McFsEntryPS1), 0);
		fse->mode = mode;
		fse->linked_block = -1;
		fse->edc = mcman_calcEDC(fse, sizeof(McFsEntryPS1) - 1);
		mce = mcman_get1stcacheEntp();
		mce->wr_flag |= PS1_FRAMEBIT(i);
	}

	r = McFlushCache(port, slot);
	if (r != sceMcResSucceed)
		return r;

	if (cluster < 0)
		return sceMcResFullDevice;

	mcman_devinfos[port][slot].freeclusters--;

	r = mcman_readdirentryPS1(port, slot, cluster, &fse);
	if (r != sceMcResSucceed)
		return r;

	mcman_wmemset(fse, sizeof(McFsEntryPS1), 0);
	fse->mode = PS1_MODE_INUSE | PS1_MODE_FIRST;
	fse->length = 0;
	fse->linked_block = -1;
	strncpy(fse->name, filename, sizeof(fse->name));
	if (flags & sceMcFileAttrPDAExec)
		fse->pda_app = 1;
	fse->edc = mcman_calcEDC(fse, sizeof(McFsEntryPS1) - 1);

	fh->freeclink = cluster;
	mce = mcman_get1stcacheEntp();
	mce->wr_flag |= PS1_FRAMEBIT(cluster);

	r = McFlushCache(port, slot);
	if (r != sceMcResSucceed)
		return r;

	fh->entry_dirty = 1;
	fh->status = 1;
	return fd;
}

int mcman_read1(int fd, void *buffer, int nbyte)
{
	int port = mcman_fdtable[fd].port;
	int slot = mcman_fdtable[fd].slot;
	MC_FHANDLE *fh = &mcman_fdtable[fd];
	McCacheEntry *mce;
	int r, rpos, size, offset, temp;

	if (fh->position >= fh->filesize)
		return 0;

	temp = fh->filesize - fh->position;
	if (nbyte < temp)
		temp = nbyte;
	nbyte = temp;

	rpos = 0;
	while (nbyte) {
		offset = fh->position % MCMAN_CLUSTERSIZE;
		temp = MCMAN_CLUSTERSIZE - offset;
		if (temp < nbyte)
			size = temp;
		else
			size = nbyte;

		r = mcman_fatRseekPS1(fd);
		if (r < 0)
			return r;

		r = mcman_readclusterPS1(port, slot, r, &mce);
		if (r != sceMcResSucceed)
			return r;

		memcpy((u_char *)buffer + rpos, mce->cl_data + offset, size);
		rpos += size;
		nbyte -= size;
		fh->position += size;
	}

	return rpos;
}

int mcman_write1(int fd, void *buffer, int nbyte)
{
	int port = mcman_fdtable[fd].port;
	int slot = mcman_fdtable[fd].slot;
	MC_FHANDLE *fh = &mcman_fdtable[fd];
	McCacheEntry *mce;
	int r, cluster, wpos, size, offset, temp;

	if (nbyte) {
		if (fh->entry_dirty == 0) {
			fh->entry_dirty = 1;
			r = mcman_close1(fd);
			if (r != sceMcResSucceed)
				return r;
			r = McFlushCache(port, slot);
			if (r != sceMcResSucceed)
				return r;
		}
	}

	wpos = 0;
	while (nbyte) {
		cluster = mcman_fatRseekPS1(fd);
		if (cluster == sceMcResFullDevice) {
			r = mcman_fatWseekPS1(fd);
			if (r == cluster)
				return sceMcResFullDevice;
			if (r != sceMcResSucceed)
				return r;
			cluster = mcman_fatRseekPS1(fd);
		} else if (cluster < 0) {
			return cluster;
		}

		r = mcman_readclusterPS1(port, slot, cluster, &mce);
		if (r != sceMcResSucceed)
			return r;

		offset = fh->position % MCMAN_CLUSTERSIZE;
		temp = MCMAN_CLUSTERSIZE - offset;
		if (temp < nbyte)
			size = temp;
		else
			size = nbyte;

		memcpy(mce->cl_data + offset, (u_char *)buffer + wpos, size);
		mce->wr_flag = -1;

		fh->position += size;
		temp = fh->position;
		if (temp < fh->filesize)
			temp = fh->filesize;
		fh->filesize = temp;

		nbyte -= size;
		wpos += size;
	}

	mcman_close1(fd);    /* NOTE: bug: reports bytes written even if close fails */
	return wpos;
}

/* the block of the entry of a file in use (flag 1) or deleted (flag 0) */
int mcman_getPS1direntry(int port, int slot, const u_char *filename, McFsEntryPS1 **pfse, int flag)
{
	int i, r;

	if (*filename == '/')
		filename++;
	if (mcman_chrpos(filename, '/') >= 0 || !mcman_checkpath(filename))
		return sceMcResNoEntry;    /* NOTE: bug: callers read *pfse even though it is unset here */

	for (i = 0; i < PS1_NBLOCKS; i++) {
		r = mcman_readdirentryPS1(port, slot, i, pfse);
		if (r != sceMcResSucceed)
			return r;

		if (flag) {
			if ((*pfse)->mode != (PS1_MODE_INUSE | PS1_MODE_FIRST))
				continue;
		} else {
			if ((*pfse)->mode != (PS1_MODE_FREE | PS1_MODE_FIRST))
				continue;
		}

		if (strcmp(filename, (*pfse)->name) == 0)
			return i;
	}

	return sceMcResNoEntry;
}

int mcman_dread1(int fd, struct dirent *dirent)
{
	int port = mcman_fdtable[fd].port;
	int slot = mcman_fdtable[fd].slot;
	MC_FHANDLE *fh = &mcman_fdtable[fd];
	McFsEntryPS1 *fse;
	int r;

	/* the next block that starts a file */
	while (fh->position < fh->filesize) {
		r = mcman_readdirentryPS1(port, slot, fh->position, &fse);
		if (r != sceMcResSucceed)
			return r;
		if (fse->mode == (PS1_MODE_INUSE | PS1_MODE_FIRST))
			break;
		fh->position++;
	}

	if (fh->position >= fh->filesize)
		return 0;

	fh->position++;
	mcman_wmemset(dirent, sizeof(struct dirent), 0);
	strncpy(dirent->d_name, fse->name, sizeof(fse->name));
	dirent->d_name[sizeof(fse->name)] = 0;

	dirent->d_stat.st_mode = sceMcFileAttrPS1 | SCE_STM_C | SCE_STM_F | SCE_STM_X | SCE_STM_W | SCE_STM_R;
	if (fse->pda_app)
		dirent->d_stat.st_mode |= sceMcFileAttrPDAExec;

	if (fse->has_metadata) {    /* redundant as written */
		memcpy(dirent->d_stat.st_ctime, &fse->created, sizeof(sceMcStDateTime));
		memcpy(dirent->d_stat.st_mtime, &fse->modified, sizeof(sceMcStDateTime));
		dirent->d_stat.st_size = fse->byte_size;
		dirent->d_stat.st_attr = fse->attr;
	} else {
		dirent->d_stat.st_size = fse->length;
	}

	return 1;
}

int mcman_getstat1(int port, int slot, const u_char *filename, struct stat *stat)
{
	McFsEntryPS1 *fse;
	int r;

	r = mcman_getPS1direntry(port, slot, filename, &fse, 1);
	if ((fse->mode & PS1_MODE_MASK) == PS1_MODE_FREE)    /* NOTE: bug: fse may be unset on error */
		r = sceMcResNoEntry;
	if (r < 0)
		return r;

	mcman_wmemset(stat, sizeof(struct stat), 0);

	stat->st_mode = SCE_STM_C | SCE_STM_F | SCE_STM_X | SCE_STM_W | SCE_STM_R;
	if (fse->has_metadata) {    /* redundant as written */
		if (fse->file_mode & sceMcFileAttrClosed)
			stat->st_mode |= sceMcFileAttrClosed;
		memcpy(stat->st_ctime, &fse->created, sizeof(sceMcStDateTime));
		memcpy(stat->st_mtime, &fse->modified, sizeof(sceMcStDateTime));
		stat->st_size = fse->byte_size;
		stat->st_attr = fse->attr;
	} else {
		stat->st_size = fse->length;
	}

	return sceMcResSucceed;
}

int mcman_setinfo1(int port, int slot, const u_char *filename, sceMcTblGetDir *info, int flags)
{
	McFsEntryPS1 *fse1, *fse2;
	McCacheEntry *mce;
	int r, ret;

	/* a new name must not be taken */
	ret = 0;
	if (flags & MC_INFO_NAME) {
		r = mcman_getPS1direntry(port, slot, info->EntryName, &fse1, 1);
		if (r < 0) {
			if (r != sceMcResNoEntry)
				ret = r;
			else if (strcmp(".", info->EntryName) == 0 || strcmp("..", info->EntryName) == 0
			    || info->EntryName[0] == 0 || mcman_chrpos(info->EntryName, '/') >= 0
			    || !mcman_checkpath(info->EntryName))
				ret = sceMcResNoEntry;
		} else {
			ret = sceMcResNoEntry;
		}
	}

	r = mcman_getPS1direntry(port, slot, filename, &fse2, 1);
	if ((fse2->mode & PS1_MODE_MASK) == PS1_MODE_FREE)    /* NOTE: bug: fse2 may be unset on error */
		r = sceMcResNoEntry;
	if (r < 0)
		return r;
	if (ret != sceMcResSucceed)
		return ret;

	mce = mcman_get1stcacheEntp();
	mce->wr_flag |= PS1_FRAMEBIT(r);

	/* a PS1 card keeps no times nor attributes of a PS2 */
	fse2->has_metadata = 0;
	fse2->file_mode = 0;
	flags &= ~(MC_INFO_RESERVE2 | sceMcFileInfoModify | sceMcFileInfoCreate);

	if (flags & sceMcFileInfoAttr) {
		if (info->AttrFile & sceMcFileAttrPDAExec)
			fse2->pda_app = 1;
		else
			fse2->pda_app = 0;
	}
	if (flags & MC_INFO_RESERVE2) /* redundant as written */
		fse2->attr = info->Reserve2;
	if (flags & sceMcFileInfoCreate) /* redundant as written */
		memcpy(&fse2->created, &info->_Create, sizeof(sceMcStDateTime));
	if (flags & sceMcFileInfoModify) /* redundant as written */
		memcpy(&fse2->modified, &info->_Modify, sizeof(sceMcStDateTime));
	if (flags & MC_INFO_NAME) {
		strncpy(fse2->name, info->EntryName, sizeof(fse2->name));
		fse2->name_end = 0;
	}

	fse2->edc = mcman_calcEDC(fse2, sizeof(McFsEntryPS1) - 1);

	return McFlushCache(port, slot);
}

int mcman_getdir1(int port, int slot, const u_char *dirname, int flags, int maxent, sceMcTblGetDir *info)
{
	static int mcman_PS1curcluster;
	static u_char mcman_PS1curdir[64];
	McFsEntryPS1 *fse;
	int r, nument;

	nument = 0;
	flags &= MC_GETDIR_FLAGS;

	/* a new search: the name to match, after the last '/' */
	if (flags == 0) {
		mcman_PS1curcluster = 0;
		while (mcman_chrpos(dirname, '/') >= 0)
			dirname += mcman_chrpos(dirname, '/') + 1;
		strncpy(mcman_PS1curdir, dirname, sizeof(mcman_PS1curdir) - 1);
		mcman_PS1curdir[sizeof(mcman_PS1curdir) - 1] = 0;
	}

	while (maxent) {
		if (mcman_PS1curcluster >= PS1_NBLOCKS)
			break;

		r = mcman_readdirentryPS1(port, slot, mcman_PS1curcluster, &fse);
		if (r != sceMcResSucceed)
			return r;
		mcman_PS1curcluster++;

		if (fse->mode != (PS1_MODE_INUSE | PS1_MODE_FIRST))
			continue;
		if (!mcman_checkdirpath(fse->name, mcman_PS1curdir))
			continue;

		memset(&info[nument], 0, sizeof(sceMcTblGetDir));
		info[nument].AttrFile = PS1_FILE_MODE;
		if (fse->pda_app)
			info[nument].AttrFile = PS1_FILE_MODE | sceMcFileAttrPDAExec;

		if (fse->has_metadata) {    /* redundant as written */
			if (fse->file_mode & sceMcFileAttrClosed)
				info[nument].AttrFile |= sceMcFileAttrClosed;
			info[nument].Reserve1 = fse->reserve1;
			memcpy(&info[nument]._Create, &fse->created, sizeof(sceMcStDateTime));
			memcpy(&info[nument]._Modify, &fse->modified, sizeof(sceMcStDateTime));
			info[nument].FileSizeByte = fse->byte_size;
			info[nument].Reserve2 = fse->attr;
			info[nument].PdaAplNo = mcman_PS1curcluster; /* redundant as written */
		} else {
			info[nument].FileSizeByte = fse->length;
		}

		strncpy(info[nument].EntryName, fse->name, sizeof(fse->name));
		info[nument].EntryName[sizeof(fse->name)] = 0;
		info[nument].PdaAplNo = mcman_PS1curcluster;

		nument++;
		maxent--;
	}

	return nument;
}

/*
 * Deletes the file starting at block cluster, or with flags undeletes it:
 * the blocks of its chain are marked free, or in use again.
 */
int mcman_clearPS1direntry(int port, int slot, int cluster, int flags)
{
	McFsEntryPS1 *fse;
	McCacheEntry *mce;
	int i, r;

	r = mcman_readdirentryPS1(port, slot, cluster, &fse);
	if (r != sceMcResSucceed)
		return r;

	for (i = 0; i < MCMAN_MAXFD; i++) {
		if (mcman_fdtable[i].status && mcman_fdtable[i].port == port && mcman_fdtable[i].slot == slot
		    && mcman_fdtable[i].freeclink == cluster)
			return sceMcResDeniedPermit;
	}

	if (flags == 0 ? fse->mode != (PS1_MODE_INUSE | PS1_MODE_FIRST) : fse->mode != (PS1_MODE_FREE | PS1_MODE_FIRST))
		return sceMcResNoEntry;

	for (;;) {
		mce = mcman_get1stcacheEntp();
		mce->wr_flag |= PS1_FRAMEBIT(cluster);
		fse->mode = (fse->mode & PS1_PART_MASK) | (flags ? PS1_MODE_INUSE : PS1_MODE_FREE);
		fse->edc = mcman_calcEDC(fse, sizeof(McFsEntryPS1) - 1);

		cluster = fse->linked_block;
		if (flags)
			mcman_devinfos[port][slot].freeclusters--;
		else
			mcman_devinfos[port][slot].freeclusters++;

		if (cluster < 0)
			break;

		if (mcman_readdirentryPS1(port, slot, cluster, &fse) != sceMcResSucceed)
			return r;    /* NOTE: bug: returns the earlier success */

		/* a broken chain */
		if (flags == 0 ? (fse->mode & PS1_MODE_MASK) != PS1_MODE_INUSE
		               : (fse->mode & PS1_MODE_MASK) != PS1_MODE_FREE) {
			r = McFlushCache(port, slot);
			if (r != sceMcResSucceed)
				return r;
			return sceMcResNoEntry;
		}
	}

	r = McFlushCache(port, slot);
	if (r != sceMcResSucceed)
		return r;

	return sceMcResSucceed;
}

int mcman_delete1(int port, int slot, const u_char *filename, int flags)
{
	McFsEntryPS1 *fse;
	int r;

	r = mcman_getPS1direntry(port, slot, filename, &fse, flags == 0);
	if (r < 0)
		return r;

	return mcman_clearPS1direntry(port, slot, r, flags);
}

int mcman_close1(int fd)
{
	int port = mcman_fdtable[fd].port;
	int slot = mcman_fdtable[fd].slot;
	MC_FHANDLE *fh = &mcman_fdtable[fd];
	McFsEntryPS1 *fse;
	McCacheEntry *mce;
	int r;

	r = mcman_readdirentryPS1(port, slot, fh->freeclink, &fse);
	if (r != sceMcResSucceed)
		return r;

	mce = mcman_get1stcacheEntp();
	mce->wr_flag |= PS1_FRAMEBIT(fh->freeclink);

	if (fh->filesize == 0)
		fse->length = 0;
	else
		fse->length = ((fh->filesize - 1) / PS1_BLOCKSIZE + 1) * PS1_BLOCKSIZE;

	fse->file_mode = 0;
	fse->has_metadata = 0;
	fse->byte_size = 0;
	memset(&fse->created, 0, sizeof(sceMcStDateTime));
	memset(&fse->modified, 0, sizeof(sceMcStDateTime));
	fse->edc = mcman_calcEDC(fse, sizeof(McFsEntryPS1) - 1);

	r = McFlushCache(port, slot);
	if (r != sceMcResSucceed)
		return r;

	return sceMcResSucceed;
}

/* the first free block, or with reserve 0 the number of them */
int mcman_findfree1(int port, int slot, int reserve)
{
	McFsEntryPS1 *fse;
	int i, r, nfree;

	nfree = 0;
	for (i = 0; i < PS1_NBLOCKS; i++) {
		r = mcman_readdirentryPS1(port, slot, i, &fse);
		if (r != sceMcResSucceed)
			return r;

		if ((fse->mode & PS1_MODE_MASK) == PS1_MODE_FREE) {
			if (reserve)
				return i;
			nfree++;
		}
	}

	if (reserve == 0) {
		mcman_devinfos[port][slot].freeclusters = nfree;
		if (nfree)
			return nfree;
	}

	return sceMcResFullDevice;
}

/* the page of the position of fd, or sceMcResFullDevice past the blocks of the file */
int mcman_fatRseekPS1(int fd)
{
	int port = mcman_fdtable[fd].port;
	int slot = mcman_fdtable[fd].slot;
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	MC_FHANDLE *fh = &mcman_fdtable[fd];
	McFsEntryPS1 *fse;
	int r, numclust, clust;

	numclust = fh->position / mcdi->cluster_size;
	clust = fh->freeclink;
	while (numclust--) {
		if (clust < 0)
			return sceMcResFullDevice;
		r = mcman_readdirentryPS1(port, slot, clust, &fse);
		if (r != sceMcResSucceed)
			return r;
		clust = fse->linked_block;
	}

	if (clust < 0)
		return sceMcResFullDevice;

	return (clust + 1) * (PS1_BLOCKSIZE / PS1_PAGESIZE)
	    + fh->position % mcdi->cluster_size / MCMAN_CLUSTERSIZE * (MCMAN_CLUSTERSIZE / mcdi->pagesize);
}

/* gives the file of fd the blocks up to its position */
int mcman_fatWseekPS1(int fd)
{
	int port = mcman_fdtable[fd].port;
	int slot = mcman_fdtable[fd].slot;
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	MC_FHANDLE *fh = &mcman_fdtable[fd];
	McFsEntryPS1 *fse;
	int r, numclust, clust;

	numclust = fh->position / mcdi->cluster_size;
	clust = fh->freeclink;
	while (numclust) {
		r = mcman_readdirentryPS1(port, slot, clust, &fse);
		if (r != sceMcResSucceed)
			return r;

		clust = fse->linked_block;
		if (clust < 0) {
			clust = mcman_allocPS1block(port, slot, fh);
			if (clust < 0)
				return clust;
		}
		numclust--;
	}

	return McFlushCache(port, slot);
}

/*
 * Adds a free block to the end of the file of fh. The blocks of a file stay
 * in ascending order: a block of the file past the free one is moved to it,
 * and its own block is taken as the free one.
 */
static int mcman_allocPS1block(int port, int slot, MC_FHANDLE *fh)
{
	McCacheEntry *mce;
	McFsEntryPS1 *fse1, *fse2, *fse3;
	int r, i, j, k, mcfree, clusters_per_block, pages_per_cluster;

	clusters_per_block = mcman_devinfos[port][slot].cluster_size / MCMAN_CLUSTERSIZE;
	pages_per_cluster = MCMAN_CLUSTERSIZE / mcman_devinfos[port][slot].pagesize;

	r = mcman_findfree1(port, slot, 1);
	mcfree = r;
	if (r < 0)
		return r;

	j = -1;
	for (i = fh->freeclink; i >= 0; i = fse1->linked_block) {
		if (mcfree < i) {
			/* the block i moves to the free one */
			for (k = 0; k < clusters_per_block;
			    k++) {    /* NOTE: bug: both addresses omit reserved block zero */
				mcman_freecluster(port, slot, (mcfree * clusters_per_block + k) * pages_per_cluster);
				r = mcman_readclusterPS1(port, slot, (i * clusters_per_block + k) * pages_per_cluster,
				    &mce);
				if (r != sceMcResSucceed)
					return r;
				mce->wr_flag = -1;
				mce->cluster -= (i - mcfree)
				    * clusters_per_block;    /* NOTE: bug: subtracts clusters from a frame number */
			}

			r = mcman_readdirentryPS1(port, slot, i, &fse1);
			if (r != sceMcResSucceed)
				return r;
			r = mcman_readdirentryPS1(port, slot, mcfree, &fse2);
			if (r != sceMcResSucceed)
				return r;
			mce = mcman_get1stcacheEntp();
			mce->wr_flag |= PS1_FRAMEBIT(mcfree);
			*fse2 = *fse1;

			if (j >= 0) {
				r = mcman_readdirentryPS1(port, slot, j, &fse3);
				if (r != sceMcResSucceed)
					return r;
				mce = mcman_get1stcacheEntp();
				mce->wr_flag |= PS1_FRAMEBIT(j);
				fse3->linked_block = mcfree;
				fse3->edc = mcman_calcEDC(fse3, sizeof(McFsEntryPS1) - 1);
			} else {
				fh->freeclink = mcfree;
			}
			j = mcfree;
			mcfree = i;
		} else {
			j = i;
			r = mcman_readdirentryPS1(port, slot, j, &fse1);
			if (r != sceMcResSucceed)
				return r;
		}
	}

	r = mcman_readdirentryPS1(port, slot, mcfree, &fse2);
	if (r != sceMcResSucceed)
		return r;
	mce = mcman_get1stcacheEntp();
	mce->wr_flag |= PS1_FRAMEBIT(mcfree);
	mcman_wmemset(fse2, sizeof(McFsEntryPS1), 0);
	fse2->mode = PS1_MODE_INUSE | PS1_MODE_LAST;
	fse2->linked_block = -1;
	fse2->edc = mcman_calcEDC(fse2, sizeof(McFsEntryPS1) - 1);
	mcman_devinfos[port][slot].freeclusters--;

	r = mcman_readdirentryPS1(port, slot, j, &fse3);
	if (r != sceMcResSucceed)
		return r;
	mce = mcman_get1stcacheEntp();
	mce->wr_flag |= PS1_FRAMEBIT(j);
	if (fse3->mode == (PS1_MODE_INUSE | PS1_MODE_LAST))
		fse3->mode = PS1_MODE_INUSE | PS1_MODE_MIDDLE;
	fse3->linked_block = mcfree;
	fse3->edc = mcman_calcEDC(fse3, sizeof(McFsEntryPS1) - 1);

	return mcfree;
}

/*
 * Whether a frame holds what is written to it, all ones then all zeroes:
 * 1 if it does, 0 if not, -5 or -6 when it cannot be written or read.
 */
int mcman_PS1pagetest(int port, int slot, int page)
{
	int i;

	for (i = 0; i < PS1_PAGESIZE / sizeof(u_int); i++)
		*(mcman_PS1page.words + i) = 0xffffffff;

	if (McWritePS1PDACard(port, slot, page, mcman_PS1page.bytes) != sceMcResSucceed)
		return sceMcResDeniedPermit;
	if (McReadPS1PDACard(port, slot, page, mcman_PS1page.bytes) != sceMcResSucceed)
		return sceMcResNotEmpty;

	for (i = 0; i < PS1_PAGESIZE / sizeof(u_int); i++) {
		if (*(mcman_PS1page.words + i) != 0xffffffff)
			return 0;
	}

	for (i = 0; i < PS1_PAGESIZE / sizeof(u_int); i++)
		*(mcman_PS1page.words + i) = 0;

	if (McWritePS1PDACard(port, slot, page, mcman_PS1page.bytes) != sceMcResSucceed)
		return sceMcResDeniedPermit;
	if (McReadPS1PDACard(port, slot, page, mcman_PS1page.bytes) != sceMcResSucceed)
		return sceMcResNotEmpty;

	for (i = 0; i < PS1_PAGESIZE / sizeof(u_int); i++) {
		if (*(mcman_PS1page.words + i) != 0)
			return 0;
	}

	return 1;
}

int mcman_unformat1(int port, int slot)
{
	int i;

	for (i = 0; i < PS1_PAGESIZE / sizeof(u_int); i++)
		*(mcman_PS1page.words + i) = 0;

	for (i = 0; i < PS1_NFRAMES; i++) {
		if (McWritePS1PDACard(port, slot, i, mcman_PS1page.bytes) != sceMcResSucceed)
			return PS1_ERR_FORMAT;
	}

	return sceMcResSucceed;
}

/*
 * Reads the directory into the cache and frees the blocks of broken files:
 * chains that do not end, run into a free block or into another file, or
 * mix blocks in use and free.
 */
int mcman_cachePS1dirs(int port, int slot)
{
	McFsEntryPS1 *fse[PS1_NBLOCKS];
	McCacheEntry *mce[2];
	int owner[PS1_NBLOCKS];
	int i, j, r, mode;

	for (i = 0; i < PS1_NBLOCKS; i++) {
		r = mcman_readdirentryPS1(port, slot, i, &fse[i]);
		if (r != sceMcResSucceed)
			return r;

		/* frame zero and the 15 directory entries span two cache clusters */
		if (i == 0)
			mce[0] = mcman_get1stcacheEntp();
		else if (i == PS1_SECOND_DIR_INDEX)
			mce[1] = mcman_get1stcacheEntp();
	}

	memset(owner, -1, sizeof(owner));

	for (i = 0; i < PS1_NBLOCKS; i++) {
		if ((fse[i]->mode & PS1_PART_MASK) != PS1_MODE_FIRST)
			continue;

		/* follow the chain of the file */
		mode = fse[i]->mode & PS1_MODE_MASK;
		j = fse[i]->linked_block;
		owner[i] = i;
		while (j >= 0) {    /* NOTE: bug: no upper bound on the next block */
			if ((fse[j]->mode & PS1_MODE_MASK) != mode)
				mode = 0;
			if (fse[j]->mode == PS1_MODE_FREE)
				break;
			if (owner[j] != -1)
				break;
			owner[j] = i;
			j = fse[j]->linked_block;
		}

		if (j < 0 && mode != 0)
			continue;

		for (j = 0; j < PS1_NBLOCKS; j++) {
			if (owner[j] != i)
				continue;
			memset(fse[j], 0, sizeof(McFsEntryPS1));
			fse[j]->mode = PS1_MODE_FREE;
			fse[j]->linked_block = -1;
			fse[j]->edc = mcman_calcEDC(fse[j], sizeof(McFsEntryPS1) - 1);
			mce[j >= PS1_SECOND_DIR_INDEX]->wr_flag |= PS1_FRAMEBIT(j);
		}
	}

	/* blocks of no file */
	for (i = 0; i < PS1_NBLOCKS; i++) {
		if (owner[i] != -1 || fse[i]->mode == PS1_MODE_FREE)
			continue;
		memset(fse[i], 0, sizeof(McFsEntryPS1));
		fse[i]->mode = PS1_MODE_FREE;
		fse[i]->linked_block = -1;
		fse[i]->edc = mcman_calcEDC(fse[i], sizeof(McFsEntryPS1) - 1);
		mce[i >= PS1_SECOND_DIR_INDEX]->wr_flag |= PS1_FRAMEBIT(i);
	}

	return sceMcResSucceed;
}

/* Mark any old mapping and keep looking for a new spare for this frame. */
int mcman_fillPS1backuparea(int port, int slot, int block)
{
	int i;

	memset(mcman_PS1page.bytes, 0, PS1_PAGESIZE);

	for (i = 0; i < PS1_MAXBADBLOCKS; i++) {
		if (mcman_devinfos[port][slot].bad_block_list[i] == block) {
			mcman_devinfos[port][slot].bad_block_list[i] = block | PS1_BADBLOCK_REPLACING;
			mcman_PS1page.bad_block = block | PS1_BADBLOCK_REPLACING;
			mcman_PS1page.bytes[PS1_PAGESIZE - 1] = mcman_calcEDC(mcman_PS1page.bytes, PS1_PAGESIZE - 1);
			if (McWritePS1PDACard(port, slot, PS1_BADBLOCK_FRAME + i, mcman_PS1page.bytes)
			    != sceMcResSucceed)
				return PS1_ERR_BAD_FRAME_LIST;
		} else if (mcman_devinfos[port][slot].bad_block_list[i] < 0) {
			mcman_PS1page.bad_block = block;
			mcman_PS1page.bytes[PS1_PAGESIZE - 1] = mcman_calcEDC(mcman_PS1page.bytes, PS1_PAGESIZE - 1);
			if (McWritePS1PDACard(port, slot, PS1_BADBLOCK_FRAME + i, mcman_PS1page.bytes)
			    != sceMcResSucceed)
				return PS1_ERR_BAD_FRAME_LIST;
			mcman_devinfos[port][slot].bad_block_list[i] = block;
			return sceMcResSucceed;
		}
	}

	return sceMcResFailReplace;
}
