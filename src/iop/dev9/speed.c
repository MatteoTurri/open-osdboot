/*
 * SPEED, the interface controller on the device: its interrupts, the DMA
 * channel the device shares, and the start of the device.
 */

#include <kernel.h>
#include <dmacman.h>
#include <stdio.h>
#include <speedregs.h>
#include "dev9priv.h"

#define SPD_NINTR           16

/* the manufacturer and product code of the card in its CIS */
#define SPEED_MANFID        0x00f15300

#define SMAP_PROBE_RETRY_DELAY  4500000

static int dma_lock_sem;
static dev9_intr_cb_t dev9_intr_cbs[SPD_NINTR];

void SpdRegisterIntrHandler(int intr, dev9_intr_cb_t cb)
{
	dev9_intr_cbs[intr] = cb;
}

/* Calls the handler of each interrupt SPEED raises, and every handler when
   a card-detect input changes. */
static int dev9_intr_dispatch(int flag)
{
	int i, bit;

	if (flag) {
		for (i = 0; i < SPD_NINTR; i++) {
			if (dev9_intr_cbs[i] != NULL) {
				dev9_intr_cbs[i](flag);
			}
		}
	}
	while (SPD_REG16(SPD_R_INTR_STAT) & SPD_REG16(SPD_R_INTR_MASK)) {
		for (i = 0; i < SPD_NINTR; i++) {
			if (dev9_intr_cbs[i] != NULL) {
				bit = (SPD_REG16(SPD_R_INTR_STAT) & SPD_REG16(SPD_R_INTR_MASK)) >> i;
				if (bit & 1) {
					dev9_intr_cbs[i](flag);
				}
			}
		}
	}
	return 0;
}

void SpdIntrEnable(int mask)
{
	int oldstat;

	CpuSuspendIntr(&oldstat);
	SPD_REG16(SPD_R_INTR_MASK) = SPD_REG16(SPD_R_INTR_MASK) | mask;
	CpuResumeIntr(oldstat);
}

void SpdIntrDisable(int mask)
{
	int oldstat;

	CpuSuspendIntr(&oldstat);
	SPD_REG16(SPD_R_INTR_MASK) = SPD_REG16(SPD_R_INTR_MASK) & ~mask;
	CpuResumeIntr(oldstat);
}

/*
 * Transfers bcr, blocks << 16 | words a block, between buf and the device
 * ctrl (SPD_DMA_ATA or SPD_DMA_SMAP) on DMA channel 8; dir is the direction
 * bit of CHCR. Returns when the transfer has ended.
 */
int SpdDmaTransfer(int ctrl, void *buf, int bcr, int dir)
{
	int res;

	if ((res = WaitSema(dma_lock_sem)) < 0) {
		return res;
	}
	if (SPD_REG16(SPD_R_REV_1) < SPD_REV_ES2) {
		SPD_REG16(SPD_R_DMA_CTRL) = (ctrl & DMA_CTRL_EARLY_MASK) | DMA_CTRL_EARLY_BASE;
	} else {
		SPD_REG16(SPD_R_DMA_CTRL) = (ctrl & DMA_CTRL_DEV_MASK) | DMA_CTRL_ATA;
	}
	DMA8_MADR = (u_int)buf;
	DMA8_BCR = bcr;
	DMA8_CHCR = dir | CHCR_BIT30 | DMAC_CHCR_TR | DMAC_CHCR_BLOCK;
	while (DMA8_CHCR & DMAC_CHCR_TR) {
	}
	SignalSema(dma_lock_sem);
	return 0;
}

int dev9_init(void)
{
	struct SemaParam sema;
	int oldstat, res, i;

	sema.attr = SA_THPRI;
	sema.initCount = 1;
	sema.maxCount = 1;
	sema.option = 0;
	if ((dma_lock_sem = CreateSema(&sema)) <= 0) {
		return -1;
	}
	DisableIntr(INUM_DMA_8, &res);
	CpuSuspendIntr(&oldstat);
	dmac_set_dpcr2(dmac_get_dpcr2() | DPCR2_DMA8_EN);
	CpuResumeIntr(oldstat);
	dev9_set_stat(DEV9_STAT_SPEED);
	SpdIntrDisable((1 << SPD_NINTR) - 1);
	dev9_set_intr_cb(dev9_intr_dispatch);
	for (i = 0; i < SPD_NINTR; i++) {
		dev9_intr_cbs[i] = NULL;
	}
	return 0;
}

/*
 * Sony's SPEED reads register 0x20 as 1 in the expansion bay; an adapter not
 * made by Sony does not drive the upper byte, so a 16-bit read differs.
 * Nothing in this driver writes the register there.
 */
static int speed_is_third_party(void)
{
	return dev9type == DEV9_TYPE_EXPBAY && SPD_REG16(SPD_R_20) != 1;
}

/*
 * Powers the card and checks that it is a SPEED. While its SMAP fails the
 * check, powers it off and starts again, without a limit. An adapter not
 * made by Sony skips the check, which it always fails.
 */
int speed_device_init(void)
{
again:
	if (dev9_device_probe() < 0) {
		printf("dev9: no card\n");
		return -1;
	}
	dev9_device_reset();
	if (dev9_card_find_manfid(SPEED_MANFID)) {
		printf("dev9: SPEED Lite not found\n");
		Dev9CardStop();
		return -1;
	}
	if (dev9_ssbus_mode(SSBUS_5V)) {
		printf("dev9: can not change ssbus mode\n");
		Dev9CardStop();
		return -1;
	}
	if (speed_is_third_party()) {
		DPRINTF(("dev9: third-party adapter, no Ethernet test\n"));
	} else if (smap_device_probe()) {
		DPRINTF(("dev9: Ethernet test failed, power off\n"));
		Dev9CardStop();
		DelayThread(SMAP_PROBE_RETRY_DELAY);
		goto again;
	}
	{
		u_short spdrev = SPD_REG16(SPD_R_REV_1);
		char *spdnames[] = { "unknown", "TS", "ES1", "ES2" };
		int idx = spdrev;

		switch (idx) {
		case SPD_REV_TS:
			idx = 1;
			break;
		case SPD_REV_ES1:
		case SPD_REV_ES2:
			idx -= SPD_REV_ES1 - 2; /* ES1 and ES2 occupy slots 2 and 3 */
			break;
		default:
			idx = 0;
			break;
		}
		if (idx) {
			printf("dev9: Speed chip: %s\n", spdnames[idx]);
		} else {
			printf("dev9: Speed chip: Rev%x\n", SPD_REG16(SPD_R_REV_1));
		}
	}
	return 0;
}
