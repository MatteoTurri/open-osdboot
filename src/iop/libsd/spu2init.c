/* libsd: the first values of the registers of the SPU2. */

#include "sdpriv.h"

#define SPU_BUS_DELAY 0x200b31e1

/* Maps the SPU2 on the bus of the IOP and enables its DMA channels. */
void InitSpu2(void)
{
	IOP_REG(SSBUS_SPU2_ADDR) = SPU2_BASE;
	IOP_REG(SSBUS_SPU2_END) = SPU2_BASE + 0x800;
	IOP_REG(IOP_DPCR) |= 0x80000;       /* DMA channel 4 on */
	IOP_REG(IOP_DPCR2) |= 8;            /* DMA channel 7 on */
	IOP_REG(SSBUS_SPU_DELAY) = SPU_BUS_DELAY;
	IOP_REG(SSBUS_SPU2_DELAY) = SPU_BUS_DELAY;
}

/* The S/PDIF output, its media cleared when flag is set. */
void InitSpdif(int flag)
{
	SPU2_REG(SD_R_SPDIF_MODE) = 0x900;
	SPU2_REG(SD_R_SPDIF_MEDIA) = SD_SPDIF_MEDIA_DEFAULT;
	if (flag)
		SPU2_REG(SD_R_SPDIF_MEDIA) = 0;
	SPU2_REG(SD_R_SPDIF_7CA) = 8;
}

void InitHardware(void)
{
	InitSpu2();
	InitSpdif(0);
}

/* The mixing and the volumes of both cores. With flag set, the effect is left
   enabled and its volumes and work area as they are. */
void InitCoreVolume(int flag)
{
	SPU2_REG(SD_R_SPDIF_OUT) = 0xc032;
	if (flag == SD_INIT_COLD) {
		SD_CORE_REG(0, SD_R_ATTR) = SD_ATTR_ON | SD_ATTR_MUTE;
		SD_CORE_REG(1, SD_R_ATTR) = SD_ATTR_ON | SD_ATTR_MUTE | 1;
	} else {
		SD_CORE_REG(0, SD_R_ATTR) = SD_ATTR_ON | SD_ATTR_MUTE | SD_ATTR_EFFECT;
		SD_CORE_REG(1, SD_R_ATTR) = SD_ATTR_ON | SD_ATTR_MUTE | SD_ATTR_EFFECT | 1;
	}

	/* every voice to the dry and the wet mix of both sides */
	SD_CORE_REG(0, SD_R_VMIXL) = 0xffff;
	SD_CORE_REG(0, SD_R_VMIXL + 2) = 0xff;
	SD_CORE_REG(0, SD_R_VMIXR) = 0xffff;
	SD_CORE_REG(0, SD_R_VMIXR + 2) = 0xff;
	SD_CORE_REG(0, SD_R_VMIXEL) = 0xffff;
	SD_CORE_REG(0, SD_R_VMIXEL + 2) = 0xff;
	SD_CORE_REG(0, SD_R_VMIXER) = 0xffff;
	SD_CORE_REG(0, SD_R_VMIXER + 2) = 0xff;
	SD_CORE_REG(1, SD_R_VMIXL) = 0xffff;
	SD_CORE_REG(1, SD_R_VMIXL + 2) = 0xff;
	SD_CORE_REG(1, SD_R_VMIXR) = 0xffff;
	SD_CORE_REG(1, SD_R_VMIXR + 2) = 0xff;
	SD_CORE_REG(1, SD_R_VMIXEL) = 0xffff;
	SD_CORE_REG(1, SD_R_VMIXEL + 2) = 0xff;
	SD_CORE_REG(1, SD_R_VMIXER) = 0xffff;
	SD_CORE_REG(1, SD_R_VMIXER + 2) = 0xff;
	SD_CORE_REG(0, SD_R_MMIX) = 0xff0;
	SD_CORE_REG(1, SD_R_MMIX) = 0xffc;

	if (flag == SD_INIT_COLD) {
		SD_VOL_REG(0, SD_R_MVOLL) = 0;
		SD_VOL_REG(0, SD_R_MVOLR) = 0;
		SD_VOL_REG(1, SD_R_MVOLL) = 0;
		SD_VOL_REG(1, SD_R_MVOLR) = 0;
		SD_VOL_REG(0, SD_R_EVOLL) = 0;
		SD_VOL_REG(0, SD_R_EVOLR) = 0;
		SD_VOL_REG(1, SD_R_EVOLL) = 0;
		SD_VOL_REG(1, SD_R_EVOLR) = 0;
		SD_CORE_REG(0, SD_R_EEA) = 0xe;
		SD_CORE_REG(1, SD_R_EEA) = 0xf;
	}
	SD_VOL_REG(0, SD_R_AVOLL) = 0;
	SD_VOL_REG(0, SD_R_AVOLR) = 0;
	SD_VOL_REG(1, SD_R_AVOLL) = 0x7fff;
	SD_VOL_REG(1, SD_R_AVOLR) = 0x7fff;
	SD_VOL_REG(0, SD_R_BVOLL) = 0;
	SD_VOL_REG(0, SD_R_BVOLR) = 0;
	SD_VOL_REG(1, SD_R_BVOLL) = 0;
	SD_VOL_REG(1, SD_R_BVOLR) = 0;
}
