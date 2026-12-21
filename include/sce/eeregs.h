/* EE hardware registers used by the SCE libraries. */

#ifndef SCE_EEREGS_H
#define SCE_EEREGS_H

#include <eetypes.h>

/* timer 3 */
#define T3_MODE     ((volatile u_int *)0x10001810)

/* Tn_MODE */
#define T_MODE_CUE_M        (0x01 << 7)     /* count up enable */
#define T_MODE_CMPE_M       (0x01 << 8)     /* compare interrupt enable */

/* GIF */
#define GIF_CTRL    ((volatile u_int *)0x10003000)
#define GIF_STAT    ((volatile u_int *)0x10003020)

#define GIF_CTRL_RST_M      (0x01 << 0)
#define GIF_STAT_APATH_O    (10)            /* the path in use, two bits */

/* VIF1 */
#define VIF1_STAT   ((volatile u_int *)0x10003c00)
#define VIF1_FBRST  ((volatile u_int *)0x10003c10)
#define VIF1_ERR    ((volatile u_int *)0x10003c20)
#define VIF1_FIFO   ((volatile u_long128 *)0x10005000)

#define VIF1_STAT_VPS_M     (0x03 << 0)     /* VIF1 is busy */
#define VIF1_STAT_FQC_M     (0x1f << 24)    /* quadwords in the FIFO */
#define VIF1_FBRST_RST_M    (0x01 << 0)
#define VIF1_ERR_ME0_M      (0x01 << 1)     /* DMAtag mismatch error masked */

/* DMA channels */
#define D0_CHCR     ((volatile u_int *)0x10008000)
#define D1_CHCR     ((volatile u_int *)0x10009000)
#define D1_MADR     ((volatile u_int *)0x10009010)
#define D1_QWC      ((volatile u_int *)0x10009020)
#define D1_TADR     ((volatile u_int *)0x10009030)
#define D2_CHCR     ((volatile u_int *)0x1000a000)
#define D2_MADR     ((volatile u_int *)0x1000a010)
#define D2_QWC      ((volatile u_int *)0x1000a020)
#define D2_TADR     ((volatile u_int *)0x1000a030)
#define D3_CHCR     ((volatile u_int *)0x1000b000)
#define D4_CHCR     ((volatile u_int *)0x1000b400)
#define D5_CHCR     ((volatile u_int *)0x1000c000)
#define D6_CHCR     ((volatile u_int *)0x1000c400)
#define D7_CHCR     ((volatile u_int *)0x1000c800)
#define D8_CHCR     ((volatile u_int *)0x1000d000)
#define D9_CHCR     ((volatile u_int *)0x1000d400)

#define D_CHCR_DIR_M        (0x01 << 0)     /* 1: from memory to the device */
#define D_CHCR_MOD_M        (0x03 << 2)
#define D_CHCR_STR_M        (0x01 << 8)
#define D_MADR_SPR_M        (0x01 << 31)    /* the address is in the scratchpad */

/* DMA controller */
#define D_CTRL      ((volatile u_int *)0x1000e000)
#define D_STAT      ((volatile u_int *)0x1000e010)
#define D_PCR       ((volatile u_int *)0x1000e020)
#define D_SQWC      ((volatile u_int *)0x1000e030)
#define D_RBSR      ((volatile u_int *)0x1000e040)
#define D_RBOR      ((volatile u_int *)0x1000e050)
#define D_STADR     ((volatile u_int *)0x1000e060)
#define D_ENABLER   ((volatile u_int *)0x1000f520)
#define D_ENABLEW   ((volatile u_int *)0x1000f590)

#define D_CTRL_DMAE_M       (0x01 << 0)
#define D_CTRL_RELE_M       (0x01 << 1)
#define D_CTRL_MFD_M        (0x03 << 2)
#define D_CTRL_STS_M        (0x03 << 4)
#define D_CTRL_STD_M        (0x03 << 6)
#define D_CTRL_RCYC_M       (0x07 << 8)
#define D_CTRL_MFD_O        (2)
#define D_CTRL_STS_O        (4)
#define D_CTRL_STD_O        (6)
#define D_CTRL_RCYC_O       (8)
#define D_STAT_CIS5_M       (0x01 << 5)
#define D_ENABLER_CPND_M    (0x01 << 16)    /* transfers held */
#define D_ENABLEW_CPND_M    (0x01 << 16)

/* interrupt controller */
#define INTC_STAT   ((volatile u_int *)0x1000f000)

/* serial port */
#define SIO_ISR     ((volatile u_int *)0x1000f130)
#define SIO_TXFIFO  ((volatile u_char *)0x1000f180)

/* Dn_CHCR: control of a DMA channel */
typedef struct {
	unsigned DIR : 1;   /* direction */
	unsigned p0 : 1;
	unsigned MOD : 2;   /* mode */
	unsigned ASP : 2;   /* address stack pointer */
	unsigned TTE : 1;   /* tag transfer enable */
	unsigned TIE : 1;   /* tag interrupt enable */
	unsigned STR : 1;   /* start */
	unsigned p1 : 7;
	unsigned TAG : 16;  /* upper 16 bits of the last tag */
} tD_CHCR;

/* GS privileged registers */
#define GS_PMODE    ((volatile u_long *)0x12000000)
#define GS_SMODE2   ((volatile u_long *)0x12000020)
#define GS_DISPFB1  ((volatile u_long *)0x12000070)
#define GS_DISPLAY1 ((volatile u_long *)0x12000080)
#define GS_DISPFB2  ((volatile u_long *)0x12000090)
#define GS_DISPLAY2 ((volatile u_long *)0x120000a0)
#define GS_EXTDATA  ((volatile u_long *)0x120000c0)
#define GS_BGCOLOR  ((volatile u_long *)0x120000e0)
#define GS_CSR      ((volatile u_long *)0x12001000)

#define GS_CSR_FLUSH_M      (0x01 << 8)
#define GS_CSR_RESET_M      (0x01 << 9)
#define GS_CSR_REV_M        (0xff << 16)
#define GS_CSR_REV_O        (16)

/* CP0 Status: the EIE bit, interrupts enabled */
#define STATUS_EIE  0x10000

#endif /* SCE_EEREGS_H */
