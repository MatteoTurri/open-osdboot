/* intrman: interrupt handlers and the interrupt mask. */

#ifndef IOP_INTRMAN_H
#define IOP_INTRMAN_H

#include <types.h>

/* interrupt sources */
#define INUM_CDROM          2       /* the drive (DEV5) */
#define INUM_RTC0           4       /* the counters of timrman */
#define INUM_RTC1           5
#define INUM_RTC2           6
#define INUM_SPU2           9
#define INUM_PCMCIA         13      /* the DEV9 expansion device */
#define INUM_RTC3           14
#define INUM_RTC4           15
#define INUM_RTC5           16
#define INUM_SIO2           17
#define INUM_USB            22

/* the interrupts of DMA channels 3 (the drive), 4 and 7 (the cores of the SPU2) and 8 (DEV9) */
#define INUM_DMA_3          35
#define INUM_DMA_4          36
#define INUM_DMA_7          40
#define INUM_DMA_8          41
#define INUM_DMA_9          42      /* SIF0, to the EE */
#define INUM_DMA_10         43      /* SIF1, from the EE */

/* EnableIntr modes, or'd with the interrupt of a DMA channel */
#define IMODE_DMA_IQE       0x200   /* also interrupt at each tag with its IRQ bit set */

/* RegisterIntrHandler modes */
#define HTYPE_C             1       /* a handler written in C */

int RegisterIntrHandler(int intrcode, int mode, int (*handler)(void *), void *common);
int ReleaseIntrHandler(int intrcode);
int EnableIntr(int intrcode);
int DisableIntr(int intrcode, int *oldstat);
/* KE_OK if it turned the interrupts off, an error if they were off already */
int CpuDisableIntr(void);
/* declared without a prototype: one caller passes it an argument */
int CpuEnableIntr();
int CpuSuspendIntr(int *oldstat);
int CpuResumeIntr(int oldstat);
int QueryIntrContext(void);         /* non-zero inside an interrupt handler */

/* calls func(arg) in kernel mode */
int CpuInvokeInKmode(void *func, ...);
/* the switch of threads: cb is given the registers of the thread that leaves and returns those of the next */
int SetNewCtxCb(void *cb);
/* cb tells whether an interrupt handler made another thread ready to run */
int SetShouldPreemptCb(int (*cb)(void));

#endif /* IOP_INTRMAN_H */
