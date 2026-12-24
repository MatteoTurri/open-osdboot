/* SPEED, the interface controller of the DEV9 expansion device: its registers. */

#ifndef IOP_SPEEDREGS_H
#define IOP_SPEEDREGS_H

#include <types.h>

#define SPD_REGBASE         0xb0000000
#define SPD_REG8(off)       (*(volatile u_char *)(SPD_REGBASE + (off)))
#define SPD_REG16(off)      (*(volatile u_short *)(SPD_REGBASE + (off)))
#define SPD_REG32(off)      (*(volatile u_int *)(SPD_REGBASE + (off)))

#define SPD_R_REV_1         0x02    /* the revision of the chip */
#define SPD_R_REV_3         0x04    /* SPD_CAPS_*: what the chip carries */
#define SPD_R_REV_8         0x0e
#define SPD_R_20            0x20    /* SPD_IS_THIRD_PARTY() */
#define SPD_R_DMA_CTRL      0x24    /* the device on DMA channel 8 */
#define SPD_R_INTR_STAT     0x28
#define SPD_R_INTR_MASK     0x2a
#define SPD_R_PIO_DIR       0x2c
#define SPD_R_PIO_DATA      0x2e
#define SPD_R_XFR_CTRL      0x32
#define SPD_R_DBUF_STAT     0x38    /* the data buffer of the ATA interface */
#define SPD_R_IF_CTRL       0x64
#define SPD_R_PIO_MODE      0x70    /* the timing of each transfer mode */
#define SPD_R_MWDMA_MODE    0x72
#define SPD_R_UDMA_MODE     0x74

/* SPD_R_REV_1 */
#define SPD_REV_TS          0x09
#define SPD_REV_ES1         0x10
#define SPD_REV_ES2         0x11

/* SPD_R_REV_3 */
#define SPD_CAPS_SMAP       0x01    /* the Ethernet controller */
#define SPD_CAPS_ATA        0x02
#define SPD_CAPS_DVR        0x10    /* the DVR of a PSX */

/* SPD_R_REV_8 */
#define SPD_REV8_HDD        0x02    /* a disk is attached */

/* In the expansion bay only: Sony's SPEED reads register 0x20 as 1; an adapter
   not made by Sony does not drive the upper byte, so a 16-bit read differs. */
#define SPD_IS_THIRD_PARTY() (SPD_REG16(SPD_R_20) != 1)

/* SPD_R_INTR_STAT, SpdIntrEnable() */
#define SPD_INTR_ATA0       0x01    /* the command has ended */
#define SPD_INTR_ATA1       0x02    /* the data buffer is ready */
#define SPD_INTR_ATA        (SPD_INTR_ATA0 | SPD_INTR_ATA1)

/* the interrupt numbers of SpdRegisterIntrHandler(), the bits of SPD_R_INTR_STAT */
#define SPD_INUM_ATA0       0
#define SPD_INUM_ATA1       1

/* SPD_R_PIO_DIR, SPD_R_PIO_DATA: the disk light, on when its pin is driven low */
#define SPD_PIO_LED         0x01

/* SPD_R_XFR_CTRL */
#define SPD_XFR_WRITE       0x01    /* to the disk */
#define SPD_XFR_DMA_MODE    0x06
#define SPD_XFR_DMAEN       0x80

/* SPD_R_DBUF_STAT */
#define SPD_DBUF_RESET      0x03    /* when written */
#define SPD_DBUF_NSECTORS   0x1f    /* the sectors ready, when read */

/* SPD_R_IF_CTRL */
#define SPD_IF_UDMA         0x01    /* Ultra DMA (multiword DMA when clear) */
#define SPD_IF_READ         0x02    /* from the disk */
#define SPD_IF_DMA_ENABLE   0x04
#define SPD_IF_MODE         0x48    /* base setting for the ATA driver */
#define SPD_IF_ATA_RESET    0x80

/* SPD_R_DMA_CTRL: the device selector narrows to one bit on ES2. */
#define DMA_CTRL_EARLY_MASK 0x03
#define DMA_CTRL_EARLY_BASE 0x04
#define DMA_CTRL_DEV_MASK   0x01
#define DMA_CTRL_ATA        0x06
#define DMA_CTRL_SMAP       0x07    /* bit 0 selects SMAP */

/* the ATA command and control registers */
#define ATA_R_STATUS        0x4e
#define ATA_R_COMMAND       ATA_R_STATUS
#define ATA_R_CONTROL       0x5c

#define ATA_DMA_BLOCK_SHIFT 7
#define ATA_DMA_BLOCK       (1 << ATA_DMA_BLOCK_SHIFT)
#define DMA8_BLOCKS(count, bytes) (((count) << 16) | ((bytes) / 4))

/* the FIFOs of SMAP, the Ethernet controller */
#define SMAP_TXFIFO_CTRL            0x1000
#define SMAP_TXFIFO_WR_PTR          0x1004
#define SMAP_TXFIFO_DMA_SLICE_CNT   0x1008
#define SMAP_TXFIFO_DATA            0x1100
#define SMAP_RXFIFO_CTRL            0x1030
#define SMAP_RXFIFO_RD_PTR          0x1034
#define SMAP_RXFIFO_DMA_SLICE_CNT   0x1038
#define SMAP_RXFIFO_DATA            0x1200

/* the IOP's DMA channel 8 (DEV9) */
#define DMA8_MADR           (*(volatile u_int *)0xbf801510)
#define DMA8_BCR            (*(volatile u_int *)0xbf801514)    /* blocks << 16 | words a block */
#define DMA8_CHCR           (*(volatile u_int *)0xbf801518)

/* CHCR */
#define CHCR_BIT30          0x40000000      /* set by this driver; its meaning is not known */

/* DPCR2: enable of channel 8 */
#define DPCR2_DMA8_EN       0x00000080

#endif /* IOP_SPEEDREGS_H */
