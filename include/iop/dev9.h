/* dev9: the driver of the DEV9 expansion device, its interrupts and its DMA channel. */

#ifndef IOP_DEV9_H
#define IOP_DEV9_H

#include <types.h>

/* The slot reports either edge of a card-detect input before probing again. */
#define DEV9_INTR_DEVICE        0
#define DEV9_INTR_CARD_CHANGE   1

typedef int (*dev9_intr_cb_t)(int flag);

/* The revision of the DEV9 controller: the PCMCIA slot or the expansion bay. */
#define DEV9_R_REV          0xbf80146e
#define DEV9_REV_TYPE_MASK  0xf0
#define DEV9_REV_CXD9566    0x20
#define DEV9_REV_CXD9611    0x30

/* the ctrl of SpdDmaTransfer(): the device on the DMA channel of SPEED */
#define SPD_DMA_ATA         0
#define SPD_DMA_SMAP        1

void SpdRegisterIntrHandler(int intr, dev9_intr_cb_t cb);
int SpdDmaTransfer(int ctrl, void *buf, int bcr, int dir);
void Dev9CardStop(void);
void SpdIntrEnable(int mask);
void SpdIntrDisable(int mask);
/* In a debug build only: a printf whose output osdboot also shows. */
int Dev9Log(const char *fmt, ...);

#endif /* IOP_DEV9_H */
