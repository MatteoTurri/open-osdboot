/* dev9: the driver of the DEV9 expansion device, its interrupts and its DMA channel. */

#ifndef IOP_DEV9_H
#define IOP_DEV9_H

#include <types.h>

/* The slot reports either edge of a card-detect input before probing again. */
#define DEV9_INTR_DEVICE        0
#define DEV9_INTR_CARD_CHANGE   1

typedef int (*dev9_intr_cb_t)(int flag);

/* the ctrl of SpdDmaTransfer(): the device on the DMA channel of SPEED */
#define SPD_DMA_ATA         0
#define SPD_DMA_SMAP        1

void SpdRegisterIntrHandler(int intr, dev9_intr_cb_t cb);
int SpdDmaTransfer(int ctrl, void *buf, int bcr, int dir);
void Dev9CardStop(void);
void SpdIntrEnable(int mask);
void SpdIntrDisable(int mask);

#endif /* IOP_DEV9_H */
