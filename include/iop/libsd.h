/* libsd: the low-level sound library over the SPU2. */

#ifndef IOP_LIBSD_H
#define IOP_LIBSD_H

#include <types.h>

#define SD_VOICES_PER_CORE      24
#define SD_SAMPLE_RATE          48000
#define SD_DMA_BLOCK_SHIFT      6
#define SD_DMA_BLOCK_BYTES      (1 << SD_DMA_BLOCK_SHIFT)

/* a voice of a core: SD_VOICE(core, voice) | SD_VP_* */
#define SD_VOICE(core, v)       ((core) | ((v) << 1))

/* sceSdSetParam: the parameters of a voice and of a core */
#define SD_VP_VOLL              (0x00 << 8)
#define SD_VP_VOLR              (0x01 << 8)
#define SD_VP_PITCH             (0x02 << 8)
#define SD_VP_ADSR1             (0x03 << 8)
#define SD_VP_ADSR2             (0x04 << 8)
#define SD_VP_ENVX              (0x05 << 8)
#define SD_VP_VOLXL             (0x06 << 8)
#define SD_VP_VOLXR             (0x07 << 8)
#define SD_P_MMIX               (0x08 << 8)
#define SD_P_MVOLL              ((0x09 << 8) | 0x80)
#define SD_P_MVOLR              ((0x0a << 8) | 0x80)
#define SD_P_EVOLL              ((0x0b << 8) | 0x80)
#define SD_P_EVOLR              ((0x0c << 8) | 0x80)
#define SD_P_AVOLL              ((0x0d << 8) | 0x80)
#define SD_P_AVOLR              ((0x0e << 8) | 0x80)
#define SD_P_BVOLL              ((0x0f << 8) | 0x80)
#define SD_P_BVOLR              ((0x10 << 8) | 0x80)
#define SD_P_MVOLXL             ((0x11 << 8) | 0x80)
#define SD_P_MVOLXR             ((0x12 << 8) | 0x80)

/* sceSdSetSwitch: a bit for each voice of a core */
#define SD_S_PMON               (0x13 << 8)
#define SD_S_NON                (0x14 << 8)
#define SD_S_KON                (0x15 << 8)
#define SD_S_KOFF               (0x16 << 8)
#define SD_S_ENDX               (0x17 << 8)
#define SD_S_VMIXL              (0x18 << 8)
#define SD_S_VMIXEL             (0x19 << 8)
#define SD_S_VMIXR              (0x1a << 8)
#define SD_S_VMIXER             (0x1b << 8)

/* sceSdSetAddr: addresses in sound memory, in bytes */
#define SD_A_ESA                (0x1c << 8)
#define SD_A_EEA                (0x1d << 8)
#define SD_A_TSA                (0x1e << 8)
#define SD_A_IRQA               (0x1f << 8)
#define SD_VA_SSA               ((0x20 << 8) | 0x40)
#define SD_VA_LSAX              ((0x21 << 8) | 0x40)
#define SD_VA_NAX               ((0x22 << 8) | 0x40)

/* sceSdSetCoreAttr */
#define SD_C_EFFECT_ENABLE      (1 << 1)
#define SD_C_IRQ_ENABLE         (2 << 1)
#define SD_C_MUTE_ENABLE        (3 << 1)
#define SD_C_NOISE_CLK          (4 << 1)
#define SD_C_SPDIF_MODE         (5 << 1)

/* SD_C_SPDIF_MODE: the output, the copy protection and the media */
#define SD_SPDIF_OUT_PCM        0x0000
#define SD_SPDIF_OUT_BITSTREAM  0x0001
#define SD_SPDIF_OUT_OFF        0x0002
#define SD_SPDIF_OUT_BYPASS     0x000f
#define SD_SPDIF_COPY_NORMAL    0x0000
#define SD_SPDIF_COPY_PROHIBIT  0x0080
#define SD_SPDIF_MEDIA_CD       0x0000
#define SD_SPDIF_MEDIA_DVD      0x0800

/* sceSdInit */
#define SD_INIT_COLD            0       /* reset the SPU2 and clear its state */
#define SD_INIT_HOT             1

/* sceSdVoiceTrans, sceSdBlockTrans */
#define SD_TRANS_MODE_WRITE     0
#define SD_TRANS_MODE_READ      1
#define SD_TRANS_MODE_STOP      2
#define SD_TRANS_MODE_WRITE_FROM 3      /* block: write, starting from an address in the buffer */
#define SD_TRANS_BY_DMA         0x00
#define SD_TRANS_BY_IO          0x08
#define SD_BLOCK_ONESHOT        (0 << 4)
#define SD_BLOCK_LOOP           (1 << 4)
#define SD_BLOCK_MEM_DRY        (1 << 6)    /* core 1: the block replaces its output */
#define SD_BLOCK_MEM_WET        (1 << 7)
#define SD_BLOCK_C0_VOICE1      (0 << 8)
#define SD_BLOCK_C0_VOICE3      (1 << 8)
#define SD_BLOCK_COUNT(x)       ((x) << 12)

/* sceSdVoiceTransStatus, sceSdBlockTransStatus */
#define SD_TRANS_STATUS_WAIT    1
#define SD_TRANS_STATUS_CHECK   0

/* sceSdSetEffectAttr: the reverb types */
#define SD_REV_MODE_OFF         0
#define SD_REV_MODE_ROOM        1
#define SD_REV_MODE_STUDIO_A    2
#define SD_REV_MODE_STUDIO_B    3
#define SD_REV_MODE_STUDIO_C    4
#define SD_REV_MODE_HALL        5
#define SD_REV_MODE_SPACE       6
#define SD_REV_MODE_ECHO        7
#define SD_REV_MODE_DELAY       8
#define SD_REV_MODE_PIPE        9
#define SD_REV_MODE_MAX         10
#define SD_REV_MODE_CLEAR_WA    0x100   /* clear the work area as well */

/* sceSdProcBatch: the commands */
#define SD_BSET_PARAM           0x01
#define SD_BSET_SWITCH          0x02
#define SD_BSET_ADDR            0x03
#define SD_BSET_CORE            0x04
#define SD_WRITE_IOP            0x05
#define SD_WRITE_EE             0x06
#define SD_RETURN_EE            0x07
#define SD_BGET_PARAM           0x11
#define SD_BGET_SWITCH          0x12
#define SD_BGET_ADDR            0x13
#define SD_BGET_CORE            0x14

typedef struct {
	u_short func;
	u_short entry;
	u_int value;
} sceSdBatch;

typedef struct {
	int core;
	int mode;
	short depth_L;
	short depth_R;
	int delay;
	int feedback;
} sceSdEffectAttr;

typedef int (*sceSdTransIntrHandler)(int core, void *arg);
typedef int (*sceSdSpu2IntrHandler)(int core_bit, void *arg);
typedef int (*IntrCallback)();

int sceSdInit(int flag);
int sceSdQuit(void);
void sceSdSetParam(u_short entry, u_short value);
u_short sceSdGetParam(u_short entry);
void sceSdSetSwitch(u_short entry, u_int value);
u_int sceSdGetSwitch(u_short entry);
void sceSdSetAddr(u_short entry, u_int value);
u_int sceSdGetAddr(u_short entry);
void sceSdSetCoreAttr(u_short entry, u_short value);
u_short sceSdGetCoreAttr(u_short entry);
u_short sceSdNote2Pitch(u_short center_note, u_short center_fine, u_short note, short fine);
u_short sceSdPitch2Note(u_short center_note, u_short center_fine, u_short pitch);
int sceSdProcBatch(sceSdBatch *batch, u_int *rets, u_int num);
int sceSdProcBatchEx(sceSdBatch *batch, u_int *rets, u_int num, u_int voice);
int sceSdVoiceTrans(short channel, u_short mode, u_char *iopaddr, u_char *spuaddr, u_int size);
int sceSdBlockTrans(short channel, u_short mode, u_char *iopaddr, u_int size, ...);
int sceSdVoiceTransStatus(short channel, short flag);
u_int sceSdBlockTransStatus(short channel, short flag);
IntrCallback sceSdSetTransCallback(u_short channel, IntrCallback cb);
IntrCallback sceSdSetIRQCallback(IntrCallback cb);
int sceSdSetEffectAttr(int core, sceSdEffectAttr *attr);
void sceSdGetEffectAttr(int core, sceSdEffectAttr *attr);
int sceSdClearEffectWorkArea(int core, int channel, int effect_mode);
sceSdTransIntrHandler sceSdSetTransIntrHandler(int channel, sceSdTransIntrHandler func, void *arg);
sceSdSpu2IntrHandler sceSdSetSpu2IntrHandler(sceSdSpu2IntrHandler func, void *arg);

#endif /* IOP_LIBSD_H */
