/*
 * IOP DMA relay: moves the data of the hard disk (ATA) and of the network
 * adaptor (SMAP) between the DEV9 expansion device and the EE for the Linux
 * kernel, which asks for each transfer by SIF RPC.
 */

#include <kernel.h>
#include <speedregs.h>
#include <dmacman.h>
#include <atad.h>
#include <sif.h>
#include <sifrpc.h>
#include <stdio.h>
#include "dmarelay.h"

ModuleInfo Module = { "dmarelay", 0x0102 };

/* the transmit and receive memory of SMAP's FIFOs */
#define SMAP_TXBUFSIZE      (4 * 1024)
#define SMAP_RXBUFSIZE      (16 * 1024)

/* SPD_R_IF_CTRL: base setting for the relay */
#define RELAY_IF_MODE       0x78

/* the type of the DEV9 controller */
#define DEV9_REV            (*(volatile u_short *)0xbf80146e)
#define DEV9_REV_TYPE_MASK  0xf0
#define DEV9_REV_EXPBAY     0x30

/* the reads of SPD_R_20 that tell a third-party adapter */
#define THIRD_PARTY_READS   8

/* SMAP_*FIFO_CTRL */
#define FIFO_DMA_EN         0x02

/* a slice of an SMAP DMA transfer */
#define SMAP_DMA_SLICE      64
#define SMAP_DMA_MIN_SLICES 2

/* channel 9 (SIF0, IOP to EE) */
#define DMA9_CHCR           (*(volatile u_int *)0xbf801528)
#define DMA_DPCR2           (*(volatile u_int *)0xbf801570)

/* event flag bits */
#define EV_DMA_DONE         0x01    /* the DEV9 DMA has ended */
#define EV_ATA_BREAK        0x02    /* the kernel breaks the ATA transfer */
#define EV_SMAP_BREAK       0x04    /* the kernel breaks the SMAP transfer */
#define EV_SIF_DONE         0x08    /* the SIF DMA to the EE has ended */

/* the threads: the RPC servers run before the transfers (lower numbers first) */
#define RPC_THREAD_PRIO     20
#define DMA_THREAD_PRIO     21
#define THREAD_STACK_SIZE   0x1000
#define END_STACK_SIZE      0x400   /* the services that break a transfer */

/* the semaphore that gives one transfer the DMA channel at a time, and the
   event flag that the interrupt and the break services set */
struct dmarelay_sync {
	int sema;
	int evf;
};

static struct dmarelay_sync sync;
static u_char ata_buf[ATA_BUFFER_SIZE];
static u_char smap_tx_buf[SMAP_TXBUFSIZE];
static u_char smap_rx_buf[SMAP_RXBUFSIZE];
static struct smap_dma_request smap_tx_req;
static struct smap_dma_request smap_rx_req;
static int smap_tx_ret;
static int smap_rx_ret;
static int smap_tx_tid;
static int smap_rx_tid;
static struct ata_dma_request ata_req;
static int ata_ret;
static int ata_read_tid;
static int ata_write_tid;
static sceSifQueueData ata_qd;
static sceSifServeData ata_sd;
static int ata_third_party = -1;    /* not known before the first transfer */
static int ata_active_tid;  /* the thread of the transfer in progress */
static sceSifQueueData ata_end_qd;
static sceSifServeData ata_end_sd;
static sceSifQueueData smap_tx_qd;
static sceSifServeData smap_tx_sd;
static sceSifQueueData smap_tx_end_qd;
static sceSifServeData smap_tx_end_sd;
static sceSifQueueData smap_rx_qd;
static sceSifServeData smap_rx_sd;
static sceSifQueueData smap_rx_end_qd;
static sceSifServeData smap_rx_end_sd;

/* The interrupt of the end of a DEV9 DMA transfer. */
static int dev9_dma_intr(void *arg)
{
	iSetEventFlag(((struct dmarelay_sync *)arg)->evf, EV_DMA_DONE);
	return 1;
}

/* Sony's SPEED reads register 0x20 as 1 in the expansion bay; an adapter not
   made by Sony does not drive the upper byte, so a 16-bit read differs. */
static int is_third_party(void)
{
	int i;

	if ((DEV9_REV & DEV9_REV_TYPE_MASK) != DEV9_REV_EXPBAY) {
		return 0;
	}
	for (i = 0; i < THIRD_PARTY_READS; i++) {
		if (SPD_REG16(SPD_R_20) != 1) {
			return 1;
		}
	}
	return 0;
}

/* Sets up SPEED for an ATA DMA transfer in the direction dir. The DMA mode
   is kept; bits 3 to 6 of the interface control and 1 and 2 of the transfer
   control are set for every transfer. On a third-party adapter any write to
   the transfer control sets the direction and empties the data buffer, so
   the DMA is enabled here, with the direction, and not touched again; the
   registers get the values, the order and the 16-bit writes of ATAD. */
static void ata_dma_setup(int dir)
{
	if (ata_third_party < 0) {
		ata_third_party = is_third_party();
	}
	if (ata_third_party) {
		SPD_REG16(SPD_R_DBUF_STAT) = SPD_DBUF_RESET;
		SPD_REG16(SPD_R_IF_CTRL) = (SPD_REG16(SPD_R_IF_CTRL) & SPD_IF_UDMA)
		    | ((dir == ATA_DIR_READ) ? SPD_IF_MODE | SPD_IF_DMA_ENABLE | SPD_IF_READ
		                             : SPD_IF_MODE | SPD_IF_DMA_ENABLE);
		SPD_REG16(SPD_R_XFR_CTRL) = dir | (SPD_XFR_DMAEN | SPD_XFR_DMA_MODE);
		SPD_REG16(SPD_R_DMA_CTRL) = DMA_CTRL_ATA;
		DMA8_CHCR = 0;
		return;
	}
	SPD_REG8(SPD_R_IF_CTRL) = (SPD_REG8(SPD_R_IF_CTRL) & SPD_IF_UDMA)
	    | ((dir == ATA_DIR_READ) ? RELAY_IF_MODE | SPD_IF_READ | SPD_IF_DMA_ENABLE
	                             : RELAY_IF_MODE | SPD_IF_DMA_ENABLE);
	SPD_REG8(SPD_R_XFR_CTRL) = dir | SPD_XFR_DMA_MODE;
	SPD_REG8(SPD_R_DMA_CTRL) = DMA_CTRL_ATA;
	SPD_REG8(SPD_R_DBUF_STAT) = SPD_DBUF_RESET;
	DMA8_CHCR = 0;
}

/* Sends the command to the disk and starts the DMA channel. */
static void ata_dma_start(u_int command, u_int chcr)
{
	if (ata_third_party) {
		SPD_REG16(ATA_R_COMMAND) = command;
	} else {
		DMA8_CHCR = chcr;
		SPD_REG8(ATA_R_COMMAND) = command;
	}
	SPD_REG8(SPD_R_PIO_DIR) = SPD_PIO_LED;     /* the disk light on */
	SPD_REG8(SPD_R_PIO_DATA) = 0;
	if (ata_third_party) {
		DMA8_CHCR = chcr | CHCR_BIT30;
	} else {
		SPD_REG8(SPD_R_XFR_CTRL) |= SPD_XFR_DMAEN;
	}
}

/* The DMA channel is done; the buffer of a third-party adapter may not be. */
static void ata_dma_stop(void)
{
	if (!ata_third_party) {
		SPD_REG8(SPD_R_XFR_CTRL) &= ~SPD_XFR_DMAEN;
	}
}

/* Stops an ATA DMA transfer, resetting the ATA interface if asked. */
static void ata_dma_break(int reset)
{
	u_char if_ctrl;

	DMA8_CHCR = 0;
	SPD_REG8(SPD_R_XFR_CTRL) = 0;
	SPD_REG8(SPD_R_IF_CTRL) &= ~SPD_IF_DMA_ENABLE;
	if (reset) {
		if_ctrl = SPD_REG8(SPD_R_IF_CTRL);
		SPD_REG8(SPD_R_IF_CTRL) = SPD_IF_ATA_RESET;
		DelayThread(100);
		SPD_REG8(SPD_R_IF_CTRL) = if_ctrl;
	}
	printf("ATA DMA force break\n");
}

/* The end of the SIF DMA to the EE. */
static void sif_dma_done(void *arg)
{
	iSetEventFlag(((struct dmarelay_sync *)arg)->evf, EV_SIF_DONE);
}

/* Reads from the disk into the buffer by DMA, then sends the data to the
   EE areas of the request. One DEV9 transfer brings the whole request into
   the buffer; the SIF transfer of every area follows it. */
static void ata_read_thread(void)
{
	struct ata_dma_request *req = &ata_req;
	sceSifDmaData *sdd;
	u_long res;
	int oldstat;
	int ndma;               /* DEV9 transfers still to do */
	int left;               /* steps still to do */
	u_int dma_id;

	if (!sceSifCheckInit()) {
		sceSifInit();
	}
	sceSifInitRpc(0);
	for (;;) {
		while (SleepThread()) {
		}
		if (WaitSema(sync.sema)) {
			continue;
		}
		ClearEventFlag(sync.evf, 0);
		sdd = NULL;
		ata_dma_setup(ATA_DIR_READ);
		EnableIntr(INUM_DMA_8);
		DMA8_MADR = (u_int)ata_buf;
		left = req->count;
		ndma = left;
		do {
			if (ndma > 0) {
				ndma = 1;
				DMA8_BCR = DMA8_BLOCKS(req->size >> ATA_DMA_BLOCK_SHIFT, ATA_DMA_BLOCK);
				ata_dma_start(req->command, DMAC_CHCR_TR | DMAC_CHCR_BLOCK);
			}
			if (sdd != NULL) {
				left = 1;
				do {
					CpuSuspendIntr(&oldstat);
					dma_id = sceSifSetDmaIntr(sdd, req->count, sif_dma_done, &sync);
					CpuResumeIntr(oldstat);
				} while (dma_id == 0);
			}
			if (ndma > 0) {
				WaitEventFlag(sync.evf, EV_DMA_DONE | EV_ATA_BREAK, WEF_OR | WEF_CLEAR, &res);
				ata_dma_stop();
				if (res & EV_ATA_BREAK) {
					goto do_break;
				}
				ndma--;
			}
			if (sdd == NULL) {
				sdd = req->sdd;
			} else {
				sdd++;    /* redundant as written */
				left--;
			}
		} while (left > 0);
		DisableIntr(INUM_DMA_8, NULL);
		WaitEventFlag(sync.evf, EV_ATA_BREAK | EV_SIF_DONE, WEF_OR | WEF_CLEAR, &res);
		if (res & EV_ATA_BREAK) {
			ata_dma_break(0);
		}
		while (DMA9_CHCR & DMAC_CHCR_TR) {
		}
		SPD_REG8(ATA_R_CONTROL) = req->devctrl;
		if (ata_third_party) {
			/* there the kernel masks the interrupt of the disk in SPEED */
			SPD_REG16(SPD_R_INTR_MASK) |= SPD_INTR_ATA0;
		}
		SignalSema(sync.sema);
		continue;
do_break:
		DisableIntr(INUM_DMA_8, NULL);
		ata_dma_break(1);
		SignalSema(sync.sema);
	}
}

/* Writes the buffer, which the EE has filled, to the disk by DMA. */
static void ata_write_thread(void)
{
	struct ata_dma_request *req = &ata_req;
	u_long res;

	if (!sceSifCheckInit()) {
		sceSifInit();
	}
	sceSifInitRpc(0);
	for (;;) {
		while (SleepThread()) {
		}
		if (WaitSema(sync.sema)) {
			continue;
		}
		ClearEventFlag(sync.evf, 0);
		ata_dma_setup(ATA_DIR_WRITE);
		EnableIntr(INUM_DMA_8);
		DMA8_MADR = (u_int)ata_buf;
		DMA8_BCR = DMA8_BLOCKS(req->size >> ATA_DMA_BLOCK_SHIFT, ATA_DMA_BLOCK);
		ata_dma_start(req->command, DMAC_CHCR_TR | DMAC_CHCR_BLOCK | DMAC_FROM_MEM);
		WaitEventFlag(sync.evf, EV_DMA_DONE | EV_ATA_BREAK, WEF_OR | WEF_CLEAR, &res);
		ata_dma_stop();
		if (res & EV_ATA_BREAK) {
			DisableIntr(INUM_DMA_8, NULL);
			ata_dma_break(1);
			SignalSema(sync.sema);
		} else {
			DisableIntr(INUM_DMA_8, NULL);
			SignalSema(sync.sema);
		}
	}
}

static void *ata_rpc_func(u_int fno, void *buff, int size)
{
	switch (fno) {
	case SIFNUM_GetBufAddr:
		ata_ret = (int)ata_buf;
		break;
	case SIFNUM_DmaWrite:
		WakeupThread(ata_write_tid);
		ata_ret = 0;
		ata_active_tid = ata_write_tid;
		break;
	case SIFNUM_DmaRead:
		WakeupThread(ata_read_tid);
		ata_ret = 0;
		ata_active_tid = ata_read_tid;
		break;
	default:
		printf("ata_rpc_func: invalid function code (%d)\n", fno);
		ata_ret = -1;
		break;
	}
	return &ata_ret;
}

static void ata_rpc_thread(void)
{
	if (!sceSifCheckInit()) {
		sceSifInit();
	}
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&ata_qd, GetThreadId());
	sceSifRegisterRpc(&ata_sd, SIFNUM_ATA_DMA_BEGIN, ata_rpc_func, &ata_req, NULL, NULL, &ata_qd);
	sceSifRpcLoop(&ata_qd);
}

static void *ata_end_rpc_func(u_int fno, void *buff, int size)
{
	SetEventFlag(sync.evf, EV_ATA_BREAK);
	ReleaseWaitThread(ata_active_tid);
	return NULL;
}

static void ata_end_rpc_thread(void)
{
	if (!sceSifCheckInit()) {
		sceSifInit();
	}
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&ata_end_qd, GetThreadId());
	sceSifRegisterRpc(&ata_end_sd, SIFNUM_ATA_DMA_END, ata_end_rpc_func, NULL, NULL, NULL, &ata_end_qd);
	sceSifRpcLoop(&ata_end_qd);
}

/* Sends the frames of the request from the buffer to the transmit FIFO: by DMA in slices,
   then the rest word by word. */
static void *smap_tx_rpc_func(u_int fno, void *buff, int size)
{
	struct smap_dma_request *req;
	u_long res;
	u_short len;
	u_short nslices;
	u_int *p;
	int off;
	int i;

	switch (fno) {
	case SIFNUM_SmapGetTxBufAddr:
		smap_tx_ret = (int)smap_tx_buf;
		break;
	case SIFNUM_SmapDmaWrite:
		req = &smap_tx_req;
		if (WaitSema(sync.sema)) {
			smap_tx_ret = -1;
			break;
		}
		ClearEventFlag(sync.evf, 0);
		DMA8_CHCR = 0;
		FlushDcache();
		if (req->count < 1 || req->count > SMAP_DMA_ENTRIES) {
			smap_tx_ret = -1;   /* NOTE: bug: the semaphore stays taken */
			break;
		}
		len = req->size;
		SPD_REG8(SPD_R_DMA_CTRL) = DMA_CTRL_SMAP;
		SPD_REG16(SMAP_TXFIFO_WR_PTR) = req->command;
		__asm__ volatile("nop");          /* let the pointer settle */
		nslices = len / SMAP_DMA_SLICE;
		off = 0;
		if (nslices >= SMAP_DMA_MIN_SLICES) {
			EnableIntr(INUM_DMA_8);
			DMA8_MADR = (u_int)smap_tx_buf;
			DMA8_BCR = DMA8_BLOCKS(nslices, SMAP_DMA_SLICE);
			DMA8_CHCR = DMAC_CHCR_TR | DMAC_CHCR_BLOCK | DMAC_FROM_MEM;
			SPD_REG16(SMAP_TXFIFO_DMA_SLICE_CNT) = nslices;
			SPD_REG8(SMAP_TXFIFO_CTRL) = FIFO_DMA_EN;
			WaitEventFlag(sync.evf, EV_DMA_DONE | EV_SMAP_BREAK, WEF_OR | WEF_CLEAR, &res);
			if (res & EV_SMAP_BREAK) {
				DisableIntr(INUM_DMA_8, NULL);
				DMA8_CHCR = 0;
				SPD_REG8(SMAP_TXFIFO_CTRL) = 0;
				SignalSema(sync.sema);
				smap_tx_ret = -1;
				break;
			}
			DisableIntr(INUM_DMA_8, NULL);
			off = nslices * SMAP_DMA_SLICE;
		}
		p = (u_int *)&smap_tx_buf[off];
		for (i = off; i < len; i += 4) {
			SPD_REG32(SMAP_TXFIFO_DATA) = *p++;
		}
		SignalSema(sync.sema);
		smap_tx_ret = 0;
		break;
	default:
		printf("smap_tx_rpc_func: invalid function code (%d)\n", fno);
		smap_tx_ret = -1;
		break;
	}
	return &smap_tx_ret;
}

static void smap_tx_rpc_thread(void)
{
	if (!sceSifCheckInit()) {
		sceSifInit();
	}
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&smap_tx_qd, GetThreadId());
	sceSifRegisterRpc(&smap_tx_sd, SIFNUM_SMAP_TX_DMA_BEGIN, smap_tx_rpc_func, &smap_tx_req, NULL, NULL,
	    &smap_tx_qd);
	sceSifRpcLoop(&smap_tx_qd);
}

static void *smap_tx_end_rpc_func(u_int fno, void *buff, int size)
{
	SetEventFlag(sync.evf, EV_SMAP_BREAK);
	ReleaseWaitThread(smap_tx_tid);
	return NULL;
}

static void smap_tx_end_rpc_thread(void)
{
	if (!sceSifCheckInit()) {
		sceSifInit();
	}
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&smap_tx_end_qd, GetThreadId());
	sceSifRegisterRpc(&smap_tx_end_sd, SIFNUM_SMAP_TX_DMA_END, smap_tx_end_rpc_func, NULL, NULL, NULL,
	    &smap_tx_end_qd);
	sceSifRpcLoop(&smap_tx_end_qd);
}

/* Reads the frames of the request from the receive FIFO into the buffer: by DMA in slices,
   then the rest word by word. */
static void *smap_rx_rpc_func(u_int fno, void *buff, int size)
{
	struct smap_dma_request *req;
	u_long res;
	u_short len;
	u_short nslices;
	u_int *p;
	int off;
	int i;

	switch (fno) {
	case SIFNUM_SmapGetRxBufAddr:
		smap_rx_ret = (int)smap_rx_buf;
		break;
	case SIFNUM_SmapDmaRead:
		req = &smap_rx_req;
		if (WaitSema(sync.sema)) {
			smap_rx_ret = -1;
			break;
		}
		ClearEventFlag(sync.evf, 0);
		DMA8_CHCR = 0;
		if (req->count < 1 || req->count > SMAP_DMA_ENTRIES) {
			smap_rx_ret = -1;   /* NOTE: bug: the semaphore stays taken */
			break;
		}
		len = req->size;
		SPD_REG8(SPD_R_DMA_CTRL) = DMA_CTRL_SMAP;
		SPD_REG16(SMAP_RXFIFO_RD_PTR) = req->command;
		__asm__ volatile("nop");          /* let the pointer settle */
		nslices = len / SMAP_DMA_SLICE;
		off = 0;
		if (nslices >= SMAP_DMA_MIN_SLICES) {
			EnableIntr(INUM_DMA_8);
			DMA8_MADR = (u_int)smap_rx_buf;
			DMA8_BCR = DMA8_BLOCKS(nslices, SMAP_DMA_SLICE);
			DMA8_CHCR = DMAC_CHCR_TR | DMAC_CHCR_BLOCK;
			SPD_REG16(SMAP_RXFIFO_DMA_SLICE_CNT) = nslices;
			SPD_REG8(SMAP_RXFIFO_CTRL) = FIFO_DMA_EN;
			WaitEventFlag(sync.evf, EV_DMA_DONE | EV_SMAP_BREAK, WEF_OR | WEF_CLEAR, &res);
			if (res & EV_SMAP_BREAK) {
				DisableIntr(INUM_DMA_8, NULL);
				DMA8_CHCR = 0;
				SPD_REG8(SMAP_RXFIFO_CTRL) = 0;
				SignalSema(sync.sema);
				smap_rx_ret = -1;
				break;
			}
			DisableIntr(INUM_DMA_8, NULL);
			off = nslices * SMAP_DMA_SLICE;
		}
		p = (u_int *)&smap_rx_buf[off];
		for (i = off; i < len; i += 4) {
			*p++ = SPD_REG32(SMAP_RXFIFO_DATA);
		}
		SignalSema(sync.sema);
		smap_rx_ret = 0;
		break;
	default:
		printf("smap_rx_rpc_func: invalid function code (%d)\n", fno);
		smap_rx_ret = -1;
		break;
	}
	return &smap_rx_ret;
}

static void smap_rx_rpc_thread(void)
{
	if (!sceSifCheckInit()) {
		sceSifInit();
	}
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&smap_rx_qd, GetThreadId());
	sceSifRegisterRpc(&smap_rx_sd, SIFNUM_SMAP_RX_DMA_BEGIN, smap_rx_rpc_func, &smap_rx_req, NULL, NULL,
	    &smap_rx_qd);
	sceSifRpcLoop(&smap_rx_qd);
}

static void *smap_rx_end_rpc_func(u_int fno, void *buff, int size)
{
	SetEventFlag(sync.evf, EV_SMAP_BREAK);
	ReleaseWaitThread(smap_rx_tid);
	return NULL;
}

static void smap_rx_end_rpc_thread(void)
{
	if (!sceSifCheckInit()) {
		sceSifInit();
	}
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&smap_rx_end_qd, GetThreadId());
	sceSifRegisterRpc(&smap_rx_end_sd, SIFNUM_SMAP_RX_DMA_END, smap_rx_end_rpc_func, NULL, NULL, NULL,
	    &smap_rx_end_qd);
	sceSifRpcLoop(&smap_rx_end_qd);
}

#define SET_THREAD_PARAM(param, func, priority, stack_size) { \
	(param).attr = TH_C; \
	(param).entry = (func); \
	(param).initPriority = (priority); \
	(param).stackSize = (stack_size); \
	(param).option = 0; \
}

int start(int argc, char *argv[])
{
	struct SemaParam sema_param;
	struct EventFlagParam evf_param;
	struct ThreadParam thread_param;
	int thid;

	printf("IOP DMA relay module\n");

	sema_param.attr = SA_THFIFO;
	sema_param.initCount = 1;
	sema_param.maxCount = 1;
	sema_param.option = 0;
	if ((sync.sema = CreateSema(&sema_param)) <= 0) {
		printf("CreateSema() failed.\n");
		return NO_RESIDENT_END;
	}
	evf_param.attr = EA_SINGLE;
	evf_param.initPattern = 0;
	evf_param.option = 0;
	if ((sync.evf = CreateEventFlag(&evf_param)) <= 0) {
		printf("CreateEventFlag() failed.\n");
		return NO_RESIDENT_END;
	}
	CpuEnableIntr();
	DisableIntr(INUM_DMA_8, NULL);
	if (RegisterIntrHandler(INUM_DMA_8, HTYPE_C, dev9_dma_intr, &sync)) {
		printf("RegisterIntrHandler() failed.\n");
		return NO_RESIDENT_END;
	}
	DMA_DPCR2 |= DPCR2_DMA8_EN;

	SET_THREAD_PARAM(thread_param, ata_read_thread, DMA_THREAD_PRIO, THREAD_STACK_SIZE);
	if ((thid = CreateThread(&thread_param)) <= 0) {
		goto thread_failed;
	}
	StartThread(thid, 0);
	ata_read_tid = thid;

	SET_THREAD_PARAM(thread_param, ata_write_thread, DMA_THREAD_PRIO, THREAD_STACK_SIZE);
	if ((thid = CreateThread(&thread_param)) <= 0) {
		goto thread_failed;
	}
	StartThread(thid, 0);
	ata_write_tid = thid;

	SET_THREAD_PARAM(thread_param, ata_rpc_thread, RPC_THREAD_PRIO, THREAD_STACK_SIZE);
	if ((thid = CreateThread(&thread_param)) <= 0) {
		goto thread_failed;
	}
	StartThread(thid, 0);

	SET_THREAD_PARAM(thread_param, ata_end_rpc_thread, RPC_THREAD_PRIO, END_STACK_SIZE);
	if ((thid = CreateThread(&thread_param)) <= 0) {
		goto thread_failed;
	}
	StartThread(thid, 0);

	SET_THREAD_PARAM(thread_param, smap_tx_rpc_thread, RPC_THREAD_PRIO, THREAD_STACK_SIZE);
	if ((thid = CreateThread(&thread_param)) <= 0) {
		goto thread_failed;
	}
	StartThread(thid, 0);
	smap_tx_tid = thid;

	SET_THREAD_PARAM(thread_param, smap_tx_end_rpc_thread, RPC_THREAD_PRIO, END_STACK_SIZE);
	if ((thid = CreateThread(&thread_param)) <= 0) {
		goto thread_failed;
	}
	StartThread(thid, 0);

	SET_THREAD_PARAM(thread_param, smap_rx_rpc_thread, RPC_THREAD_PRIO, THREAD_STACK_SIZE);
	if ((thid = CreateThread(&thread_param)) <= 0) {
		goto thread_failed;
	}
	StartThread(thid, 0);
	smap_rx_tid = thid;

	SET_THREAD_PARAM(thread_param, smap_rx_end_rpc_thread, RPC_THREAD_PRIO, END_STACK_SIZE);
	if ((thid = CreateThread(&thread_param)) <= 0) {
		goto thread_failed;
	}
	StartThread(thid, 0);
	return RESIDENT_END;

thread_failed:
	printf("CreateThread() failed.\n");
	return NO_RESIDENT_END;
}
