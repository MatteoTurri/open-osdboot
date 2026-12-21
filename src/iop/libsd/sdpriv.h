/* libsd: the state the parts of the library share, and the registers of the SPU2. */

#ifndef SDPRIV_H
#define SDPRIV_H

#include <types.h>
#include <libsd.h>

/* the registers of the SPU2: two cores, 0x400 bytes apart */
#define SD_CORE_STRIDE          0x400
#define SD_CORE_HSHIFT          9   /* core offset in halfwords */
#define SD_VOICE_MASK           0x3e
#define SD_ENTRY_MASK           0xff00
#define SD_TRANS_MODE_MASK      3
#define SD_BLOCK_C1_OUT         0x10    /* channel flag */
#define SD_BLOCK_BOTH           0x1000  /* write mode flag */
#define SD_SPDIF_MEDIA_DEFAULT  0x200
#define SD_SPDIF_C1_OUT         4
#define SD_SPDIF_MIX            (SD_BLOCK_MEM_DRY | SD_BLOCK_MEM_WET)

#define SPU2_BASE               0xbf900000
#define SPU2_REG(off)           (*(volatile u_short *)(SPU2_BASE + (off)))
#define SD_CORE_REG(core, off)  (((volatile u_short *)(SPU2_BASE + (off)))[(core) << SD_CORE_HSHIFT])
/* the same, given the offset of the core in halfwords, core << 9 */
#define SD_CORE_REG_AT(ofs, off) (((volatile u_short *)(SPU2_BASE + (off)))[ofs])

/* the registers of a core, offsets in bytes; 16 bytes of parameters for each voice from 0 */
#define SD_R_PMON               0x180
#define SD_R_NON                0x184
#define SD_R_VMIXL              0x188
#define SD_R_VMIXEL             0x18c
#define SD_R_VMIXR              0x190
#define SD_R_VMIXER             0x194
#define SD_R_MMIX               0x198
#define SD_R_ATTR               0x19a
#define SD_R_IRQA               0x19c
#define SD_R_KON                0x1a0
#define SD_R_KOFF               0x1a4
#define SD_R_TSA                0x1a8
#define SD_R_XFER_DATA          0x1ac   /* the port of a transfer by the CPU */
#define SD_R_XFER_CTRL          0x1ae
#define SD_R_ADMAS              0x1b0   /* the cores whose block transfer is a sound input */
#define SD_R_VA_SSA             0x1c0   /* the addresses of the voices, 12 bytes each */
#define SD_R_VA_LSAX            0x1c4
#define SD_R_VA_NAX             0x1c8
#define SD_R_ESA                0x2e0
#define SD_R_EEA                0x33c
#define SD_R_ENDX               0x340
#define SD_R_STATX              0x344
/* the volumes and the effect, 0x28 bytes apart */
#define SD_VOL_REG(core, off)   (*(volatile u_short *)(SPU2_BASE + (off) + (core) * 0x28))
#define SD_R_MVOLL              0x760
#define SD_R_MVOLR              0x762
#define SD_R_EVOLL              0x764
#define SD_R_EVOLR              0x766
#define SD_R_AVOLL              0x768
#define SD_R_AVOLR              0x76a
#define SD_R_BVOLL              0x76c
#define SD_R_BVOLR              0x76e
#define SD_R_MVOLXL             0x770
#define SD_R_MVOLXR             0x772
/* common to both cores */
#define SD_R_SPDIF_OUT          0x7c0
#define SD_R_SPDIF_IRQINFO      0x7c2
#define SD_R_SPDIF_MODE         0x7c6
#define SD_R_SPDIF_MEDIA        0x7c8
#define SD_R_SPDIF_7CA          0x7ca

/* the registers of the IOP the SPU2 uses */
#define IOP_REG(addr)           (*(volatile u_int *)(addr))
#define SSBUS_SPU_DELAY         0xbf801014
#define SSBUS_SPU2_ADDR         0xbf801404
#define SSBUS_SPU2_END          0xbf80140c
#define SSBUS_SPU2_DELAY        0xbf801414
#define IOP_DPCR                0xbf8010f0
#define IOP_DPCR2               0xbf801570
/* DMA channels 4 and 7, of the two cores, 0x440 bytes apart */
#define SD_DMA_STRIDE           0x440
#define SD_DMA_HSTRIDE          (SD_DMA_STRIDE / 2)
#define SD_DMA_WSTRIDE          (SD_DMA_STRIDE / 4)
#define SD_DMA_MADR(core)       (*(volatile u_int *)(0xbf8010c0 + (core) * SD_DMA_STRIDE))
#define SD_DMA_BCR_SIZE(core)   (*(volatile u_short *)(0xbf8010c4 + (core) * SD_DMA_STRIDE))
#define SD_DMA_BCR_COUNT(core)  (*(volatile u_short *)(0xbf8010c6 + (core) * SD_DMA_STRIDE))
#define SD_DMA_CHCR(core)       (*(volatile u_int *)(0xbf8010c8 + (core) * SD_DMA_STRIDE))
/* the same registers, given the offset of the channel of a core in halfwords,
   core * 0x220; the word registers are indexed by half of it */
#define SD_DMA_HREG(ofs, off)   (((volatile u_short *)(0xbf8010c0 + (off)))[ofs])
#define SD_DMA_MADR_AT(ofs)     (((volatile u_int *)0xbf8010c0)[(ofs) / 2])
#define SD_DMA_BCR_SIZE_AT(ofs) SD_DMA_HREG(ofs, 4)
#define SD_DMA_BCR_COUNT_AT(ofs) SD_DMA_HREG(ofs, 6)
#define SD_DMA_CHCR_AT(ofs)     (((volatile u_int *)0xbf8010c8)[(ofs) / 2])
/* the same registers, given the offset of the channel of a core in words, core * 0x110 */
#define SD_DMA_WREG(ch, off)    ((volatile u_int *)(0xbf8010c0 + (off)) + (ch))
#define SD_DMA_MADR_W(ch)       (*SD_DMA_WREG(ch, 0))
#define SD_DMA_BCR_SIZE_W(ch)   (*(volatile u_short *)SD_DMA_WREG(ch, 4))
#define SD_DMA_BCR_COUNT_W(ch)  (*(volatile u_short *)SD_DMA_WREG(ch, 6))

/* the parameter of sceSdSetParam for SD_R_ATTR */
#define SD_P_ATTR               (0x23 << 8)

/* SD_R_ATTR */
#define SD_ATTR_ON              0x8000
#define SD_ATTR_MUTE            0x4000
#define SD_ATTR_EFFECT          0x0080
#define SD_ATTR_IRQ             0x0040
#define SD_ATTR_DMA_MASK        0x0030
#define SD_ATTR_DMA_IO          0x0010
#define SD_ATTR_DMA_WRITE       0x0020
#define SD_ATTR_DMA_READ        0x0030

/* SD_R_STATX */
#define SD_STATX_RESET_MASK     0x7ff
#define SD_STATX_DREQ           0x0080
#define SD_STATX_WRDY_M         0x0400  /* the port of a transfer by the CPU is busy */

/* what the DMA interrupt of a core is given: the transfer under way, the core
   in the low byte with INTR_* bits, and the argument of the program's handler */
typedef struct {
	int mode;
	void *arg;
} IntrData;
#define INTR_BLOCK              0x0100  /* a block transfer, not a voice transfer */
#define INTR_READ               0x0200  /* from the SPU2 to the IOP */
#define INTR_C1_OUT             0x0400  /* a block of core 1 to its output (channel bit 0x10) */
#define INTR_BOTH               0x0800  /* a block to the input of both cores (mode bit 0x1000) */
#define INTR_LOOP               0x1000  /* SD_BLOCK_LOOP: two halves of the buffer in turn */

/* the effect of each core, and the start of its work area in bytes */
extern sceSdEffectAttr EffectAttr[2];
extern u_int EffectAddr[2];

/* the registers of an effect; a bit of mask set for each one to write, no
   bit set for all of them */
typedef struct {
	u_int mask;
	u_short apf1_size, apf2_size;
	u_short iir_vol, comb1_vol, comb2_vol, comb3_vol, comb4_vol, wall_vol;
	u_short apf1_vol, apf2_vol;
	u_short same_l_dst, same_r_dst, comb1_l_src, comb1_r_src;
	u_short comb2_l_src, comb2_r_src, same_l_src, same_r_src;
	u_short diff_l_dst, diff_r_dst, comb3_l_src, comb3_r_src;
	u_short comb4_l_src, comb4_r_src, diff_l_src, diff_r_src;
	u_short apf1_l_dst, apf1_r_dst, apf2_l_dst, apf2_r_dst;
	u_short in_coef_l, in_coef_r;
} EffectParams;

/* the size of the work area of each effect, in units of 8 bytes */
extern int EffectSizes[SD_REV_MODE_MAX];
/* a buffer of zeros, to clear sound memory with */
extern u_char ZeroBuff[0x400];

/* the state of a voice transfer on each channel */
extern int VoiceTransComplete[2];      /* set by the interrupt of the end of the DMA */
extern volatile int TransEventFlag[2];
extern u_int VoiceTransAddr[2];
extern int VoiceTransIoMode[2];         /* by the CPU, not by DMA */
extern volatile int VoiceTransStatus[2]; /* 1 when no transfer runs */

/* the registers of the SPU2, as an array of halfwords */
extern volatile u_short *Spu2Regs;
#define SD_REGS(core, off)      (Spu2Regs[((core) << SD_CORE_HSHIFT) + ((off) >> 1)])
#define SD_VOL_REGS(core, off)  (Spu2Regs[(core) * 20 + ((off) >> 1)])

/* the callbacks and handlers the program sets */
extern IntrCallback volatile TransCallback[2];
extern sceSdTransIntrHandler volatile TransIntrHandlers[2];
extern IntrData TransIntrData[2];
extern IntrCallback IRQCallback;
extern sceSdSpu2IntrHandler volatile Spu2IntrHandler;
extern void *Spu2IntrHandlerArg;

/* effect.c */
void SetEffectRegs(int core, EffectParams *params);

/* effattr.c */
u_int GetEEA(int core);

/* spu2init.c */
void InitSpu2(void);
void InitSpdif(int flag);
void InitHardware(void);
void InitCoreVolume(int flag);

/* init.c */
void InitLibState(void);

/* trans.c */
/* the commands of DmaCtrl(), with the channel in bits 4 and up */
#define DMA_SETUP_READ          0       /* the core reads sound memory by DMA */
#define DMA_SETUP_WRITE         1
#define DMA_SET_ADDR            2       /* the address in sound memory, an argument */
#define DMA_START               3       /* the address in the IOP and the size, arguments */
#define DMA_CHECK               4       /* -1 while a transfer runs */
int DmaCtrl(int cmd, ...);
int ResetSpu2(int flag);
void SetEffectAddr(int core, int reg, u_int addr);
void WaitSpu2(int n);
int TransInterrupt(void *data);
int BlockTransStop(int channel);
int BlockTransWrite(u_char *iopaddr, u_int size, int channel, u_int mode);
int BlockTransWriteFrom(u_char *iopaddr, u_int size, int channel, u_int mode, u_char *startaddr);
int BlockTransRead(u_char *iopaddr, u_int size, int channel, u_int mode);
u_int BlockTransStatus(int channel);
int VoiceTransWrite(int core, u_char *iopaddr, u_int size);
int VoiceTransRead(int core, u_char *iopaddr, u_int size);

#endif /* SDPRIV_H */
