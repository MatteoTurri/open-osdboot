/*
 * The transfer side of SPEED's ATA interface: the direction of a DMA transfer
 * and the timings of the PIO, multiword DMA and Ultra DMA modes.
 */

#include <types.h>
#include <speedregs.h>
#include <atad.h>
#include "atadpriv.h"

/* Readies the data buffer and the DMA of the interface for a transfer. */
void ata_set_dir(int dir)
{
	SPD_REG16(SPD_R_DBUF_STAT) = SPD_DBUF_RESET;
	SPD_REG16(SPD_R_IF_CTRL) = (SPD_REG16(SPD_R_IF_CTRL) & SPD_IF_UDMA)
	    | ((dir == ATA_DIR_READ) ? SPD_IF_MODE | SPD_IF_DMA_ENABLE | SPD_IF_READ : SPD_IF_MODE | SPD_IF_DMA_ENABLE);
	SPD_REG16(SPD_R_XFR_CTRL) = dir | (SPD_XFR_DMAEN | SPD_XFR_DMA_MODE);
}

void ata_pio_mode(int mode)
{
	switch (mode) {
	case ATA_PIO4:
		SPD_REG16(SPD_R_PIO_MODE) = 0x23;
		break;
	case ATA_PIO3:
		SPD_REG16(SPD_R_PIO_MODE) = 0x24;
		break;
	case ATA_PIO2:
		SPD_REG16(SPD_R_PIO_MODE) = 0x32;
		break;
	case ATA_PIO1:
		SPD_REG16(SPD_R_PIO_MODE) = 0x72;
		break;
	default: /* ATA_PIO0 */
		SPD_REG16(SPD_R_PIO_MODE) = 0x92;
		break;
	}
}

void ata_multiword_dma_mode(int mode)
{
	switch (mode) {
	case ATA_MWDMA2:
		SPD_REG16(SPD_R_MWDMA_MODE) = 0x24;
		break;
	case ATA_MWDMA1:
		SPD_REG16(SPD_R_MWDMA_MODE) = 0x45;
		break;
	default: /* ATA_MWDMA0 */
		SPD_REG16(SPD_R_MWDMA_MODE) = 0xff;
		break;
	}
	SPD_REG16(SPD_R_IF_CTRL) = (SPD_REG16(SPD_R_IF_CTRL) & ~SPD_IF_UDMA) | SPD_IF_MODE;
}

void ata_ultra_dma_mode(int mode)
{
	switch (mode) {
	case ATA_UDMA4:
		SPD_REG16(SPD_R_UDMA_MODE) = 0x61;
		break;
	case ATA_UDMA3:
		SPD_REG16(SPD_R_UDMA_MODE) = 0x62;
		break;
	case ATA_UDMA2:
		SPD_REG16(SPD_R_UDMA_MODE) = 0x63;
		break;
	case ATA_UDMA1:
		SPD_REG16(SPD_R_UDMA_MODE) = 0x85;
		break;
	default: /* ATA_UDMA0 */
		SPD_REG16(SPD_R_UDMA_MODE) = 0xa7;
		break;
	}
	SPD_REG16(SPD_R_IF_CTRL) |= SPD_IF_MODE | SPD_IF_UDMA;
}
