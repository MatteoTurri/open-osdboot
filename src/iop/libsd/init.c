/* libsd: sceSdInit() and sceSdQuit(), and the state of the library. */

#include <kernel.h>
#include "sdpriv.h"

sceSdEffectAttr EffectAttr[2] = { { 0 }, { 0 } };
int VoiceTransComplete[2] = { 0, 0 };
volatile int TransEventFlag[2] = { 0, 0 };
static int Initialized = 0; /* unused, but part of the layout */
IntrCallback IRQCallback = NULL;
sceSdSpu2IntrHandler volatile Spu2IntrHandler = NULL;
void *Spu2IntrHandlerArg = NULL;
sceSdTransIntrHandler volatile TransIntrHandlers[2] = { NULL, NULL };
IntrData TransIntrData[2] = { { 0, NULL }, { 1, NULL } };

/* a block of silence that loops on itself, where every voice starts */
static u_short VoiceDataInit[8] = {
	0x0707,
	0x0707,
	0x0707,
	0x0707,
	0x0707,
	0x0707,
	0x0707,
	0x0707,
};
#define SILENCE_ADDR    0x2800          /* in halfwords, 0x5000 in bytes */

static char __ps2_libinfo__[16] = "PsIIlibsd   2349";

/* The interrupt of the SPU2: a core has reached its IRQ address. */
static int Spu2Interrupt(void *data)
{
	if (Spu2IntrHandler != NULL) {
		Spu2IntrHandler((SPU2_REG(SD_R_SPDIF_IRQINFO) & 0xc) >> 2, Spu2IntrHandlerArg);  /* a bit per core */
	} else if (IRQCallback != NULL) {
		IRQCallback(0);
	}
	return 1;
}

/* Writes the silent block to sound memory, points every voice of both cores at
   it with its volumes and envelope off, then keys them on and off. */
static void InitVoices(void)
{
	volatile int i;
	u_short *src = VoiceDataInit;
	volatile u_short *vp0 = &SPU2_REG(0);
	volatile u_short *vp1 = &SPU2_REG(SD_CORE_STRIDE);
	volatile u_short *va0 = &SPU2_REG(SD_R_VA_SSA);
	volatile u_short *va1 = &SPU2_REG(SD_R_VA_SSA + SD_CORE_STRIDE);
	u_short attr;

	SD_CORE_REG(0, SD_R_TSA) = 0;
	SD_CORE_REG(0, SD_R_TSA + 2) = SILENCE_ADDR;
	for (i = 0; i < 16; i++)
		SD_CORE_REG(0, SD_R_XFER_DATA) =
		    *src++; /* NOTE: bug: reads eight extra halfwords from the version string. */
	attr = SD_CORE_REG(0, SD_R_ATTR);
	SD_CORE_REG(0, SD_R_ATTR) = (attr & ~SD_ATTR_DMA_MASK) | SD_ATTR_DMA_IO;
	while (SD_CORE_REG(0, SD_R_STATX) & SD_STATX_WRDY_M)
		WaitSpu2(1);
	attr = SD_CORE_REG(0, SD_R_ATTR);
	SD_CORE_REG(0, SD_R_ATTR) = attr & ~SD_ATTR_DMA_MASK;

	for (i = 0; i < SD_VOICES_PER_CORE; i++) {
		*vp0++ = *vp1++ = 0;            /* the volumes */
		*vp0++ = *vp1++ = 0;
		*vp0++ = *vp1++ = 0x3fff;       /* the pitch */
		*vp0++ = *vp1++ = 0;            /* the envelope */
		*vp0 = *vp1 = 0;
		vp0 += 4;
		vp1 += 4;
		*va0++ = *va1++ = 0;            /* the start address */
		*va0++ = *va1++ = SILENCE_ADDR;
		va0 += 4;
		va1 += 4;
	}

	SD_CORE_REG(0, SD_R_KON) = SD_CORE_REG(1, SD_R_KON) = 0xffff;
	SD_CORE_REG(0, SD_R_KON + 2) = SD_CORE_REG(1, SD_R_KON + 2) = 0xff;
	WaitSpu2(3);
	SD_CORE_REG(0, SD_R_KOFF) = SD_CORE_REG(1, SD_R_KOFF) = 0xffff;
	SD_CORE_REG(0, SD_R_KOFF + 2) = SD_CORE_REG(1, SD_R_KOFF + 2) = 0xff;
	WaitSpu2(3);
	SD_CORE_REG(0, SD_R_ENDX) = SD_CORE_REG(0, SD_R_ENDX + 2) = 0;
}

/* Clears the state of the transfers, the callbacks and the effect, resetting
   the SPU2 first unless flag is SD_INIT_HOT. Returns -1 when an event flag
   cannot be created. */
static int Reset(int flag)
{
	struct EventFlagParam param;
	int state;

	if ((flag & 0xf) == SD_INIT_COLD)
		ResetSpu2(0);

	VoiceTransStatus[0] = 1;
	VoiceTransStatus[1] = 1;
	VoiceTransComplete[0] = 0;
	VoiceTransComplete[1] = 0;

	param.attr = EA_MULTI;
	param.initPattern = 0;
	param.option = 0;
	if (TransEventFlag[0] > 0) {
		if (QueryIntrContext())
			iClearEventFlag(TransEventFlag[0], 0);
		else
			ClearEventFlag(TransEventFlag[0], 0);
	} else {
		TransEventFlag[0] = CreateEventFlag(&param);
		if (TransEventFlag[0] <= 0)
			return -1;
	}
	if (TransEventFlag[1] > 0) {
		if (QueryIntrContext())
			iClearEventFlag(TransEventFlag[1], 0);
		else
			ClearEventFlag(TransEventFlag[1], 0);
	} else {
		TransEventFlag[1] = CreateEventFlag(&param);
		if (TransEventFlag[1] <= 0)
			return -1;
	}

	VoiceTransIoMode[0] = 0;
	VoiceTransIoMode[1] = 0;
	VoiceTransAddr[0] = 0;
	VoiceTransAddr[1] = 0;
	TransCallback[0] = NULL;
	TransCallback[1] = NULL;
	Spu2IntrHandler = NULL;
	TransIntrHandlers[0] = NULL;
	TransIntrHandlers[1] = NULL;
	IRQCallback = NULL;
	Spu2IntrHandlerArg = NULL;
	TransIntrData[0].mode = 0;
	TransIntrData[1].mode = 1;
	TransIntrData[0].arg = NULL;
	TransIntrData[1].arg = NULL;
	bzero(EffectAttr, sizeof(EffectAttr));

	if ((flag & 0xf) == SD_INIT_COLD) {
		/* an effect area of 16 bytes for each core, at the top of the last two
           128 KB blocks of sound memory */
		EffectAddr[0] = 0x1dfff0;
		EffectAddr[1] = 0x1ffff0;
		SD_CORE_REG(0, SD_R_ESA) = 0xe;
		SD_CORE_REG(0, SD_R_ESA + 2) = 0xfff8;
		SD_CORE_REG(1, SD_R_ESA) = 0xf;
		SD_CORE_REG(1, SD_R_ESA + 2) = 0xfff8;
	}

	DisableIntr(INUM_DMA_4, &state);
	DisableIntr(INUM_DMA_7, &state);
	DisableIntr(INUM_SPU2, &state);
	ReleaseIntrHandler(INUM_DMA_4);
	ReleaseIntrHandler(INUM_DMA_7);
	ReleaseIntrHandler(INUM_SPU2);
	return 0;
}

void InitLibState(void)
{
	Initialized = 0;
	TransEventFlag[0] = 0;
	TransEventFlag[1] = 0;
}

int sceSdInit(int flag)
{
	InitHardware();
	if (Reset(flag) < 0)
		return -1;
	InitVoices();
	InitCoreVolume(flag & 0xf);
	EnableIntr(INUM_DMA_4);
	EnableIntr(INUM_DMA_7);
	EnableIntr(INUM_SPU2);
	RegisterIntrHandler(INUM_DMA_4, HTYPE_C, TransInterrupt, &TransIntrData[0]);
	RegisterIntrHandler(INUM_DMA_7, HTYPE_C, TransInterrupt, &TransIntrData[1]);
	RegisterIntrHandler(INUM_SPU2, HTYPE_C, Spu2Interrupt, Spu2IntrHandlerArg);
	Initialized = 1;
	return 0;
}

int sceSdQuit(void)
{
	int state;

	BlockTransStop(0);
	BlockTransStop(1);
	if (TransEventFlag[0] > 0)
		DeleteEventFlag(TransEventFlag[0]);
	if (TransEventFlag[1] > 0)
		DeleteEventFlag(TransEventFlag[1]);
	DisableIntr(INUM_DMA_7, &state);
	DisableIntr(INUM_DMA_4, &state);
	DisableIntr(INUM_SPU2, &state);
	ReleaseIntrHandler(INUM_DMA_7);
	ReleaseIntrHandler(INUM_DMA_4);
	ReleaseIntrHandler(INUM_SPU2);
	return 0;
}
