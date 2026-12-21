/* libsd: the attributes of a core, and the S/PDIF output. */

#include "sdpriv.h"

/* Output selectors 3 and 4 modify the bitstream and PCM modes. */
#define SPDIF_OUT_MASK          0xf
#define SPDIF_STREAM_ONLY       3
#define SPDIF_PCM_C1            4
#define SPDIF_MEDIA_MASK        0xf00
#define SPDIF_MEDIA_ZERO        0x400  /* clears SD_R_SPDIF_MEDIA */
#define SPDIF_OUT_BYPASS        0x08
#define SPDIF_OUT_PCM           0x20
#define SPDIF_OUT_STREAM        0x100
#define SPDIF_OUT_FLAGS         (SPDIF_OUT_BYPASS | SPDIF_OUT_PCM | SD_BLOCK_MEM_WET | SPDIF_OUT_STREAM)
#define SPDIF_SET_MODE_BIT3     0x40
#define SPDIF_MODE_BIT3         (1 << 3)
#define SPDIF_MODE_STREAM       2
#define SPDIF_MODE_NO_COPY      0x8000
#define SPDIF_MODE_CD           0x800
#define SPDIF_MODE_MEDIA        0x1800
#define CORE_ATTR_MASK          0x0e
#define NOISE_CLOCK_MASK        0x3f
#define NOISE_CLOCK_SHIFT       8

static int SpdifSettings = 0;
/* the bit in SD_R_ATTR of SD_C_EFFECT_ENABLE, SD_C_IRQ_ENABLE, SD_C_MUTE_ENABLE, SD_C_NOISE_CLK */
static short CoreAttrShifts[] = { 7, 6, 14, 8 };

/* Sets the S/PDIF output, its copy protection and its media from mode
   (SD_SPDIF_*); returns -1 for an unknown output. */
static int SetSpdifMode(int mode)
{
	u_short out, smode;

	out = SPU2_REG(SD_R_SPDIF_OUT);
	smode = SPU2_REG(SD_R_SPDIF_MODE);
	out &= ~SPDIF_OUT_FLAGS;
	smode &= ~SPDIF_MODE_STREAM;
	switch (mode & SPDIF_OUT_MASK) {
	case SD_SPDIF_OUT_PCM:
		out |= SPDIF_OUT_PCM;
		break;
	case SPDIF_PCM_C1:
		out |= SPDIF_OUT_PCM;
		if (out & SD_SPDIF_C1_OUT)
			out |= SD_BLOCK_MEM_WET;
		break;
	case SD_SPDIF_OUT_BITSTREAM:
		out |= SPDIF_OUT_STREAM;
		smode |= SPDIF_MODE_STREAM;
		break;
	case SPDIF_STREAM_ONLY:
		out |= SPDIF_OUT_STREAM;
		break;
	case SD_SPDIF_OUT_BYPASS:
		out |= SPDIF_OUT_BYPASS;
		break;
	case SD_SPDIF_OUT_OFF:
		break;
	default:
		return -1;
	}
	if (mode & SD_SPDIF_COPY_PROHIBIT)
		smode |= SPDIF_MODE_NO_COPY;
	else
		smode &= ~SPDIF_MODE_NO_COPY;
	if (mode & SPDIF_SET_MODE_BIT3)
		smode |= SPDIF_MODE_BIT3;
	else
		smode &= ~SPDIF_MODE_BIT3;
	if ((mode & SPDIF_MEDIA_MASK) == SD_SPDIF_MEDIA_DVD) {
		SPU2_REG(SD_R_SPDIF_MEDIA) = SD_SPDIF_MEDIA_DEFAULT;
		smode |= SPDIF_MODE_MEDIA;
	} else if ((mode & SPDIF_MEDIA_MASK) == SPDIF_MEDIA_ZERO) {
		SPU2_REG(SD_R_SPDIF_MEDIA) = 0;
		smode &= ~SPDIF_MODE_MEDIA;
	} else {
		SPU2_REG(SD_R_SPDIF_MEDIA) = SD_SPDIF_MEDIA_DEFAULT;
		smode = (smode & ~SPDIF_MODE_MEDIA) | SPDIF_MODE_CD;
	}
	SPU2_REG(SD_R_SPDIF_OUT) = out;
	SPU2_REG(SD_R_SPDIF_MODE) = smode;
	SpdifSettings = mode;
	return 0;
}

/* Sets the bit of SD_R_ATTR that entry selects to bit 0 of value; attr is the
   register as it was. */
static void SetAttrBit(u_short entry, u_short value, u_short attr)
{
	int shift;

	shift = CoreAttrShifts[((entry & CORE_ATTR_MASK) >> 1) - 1];
	sceSdSetParam(SD_P_ATTR | (entry & 1), (attr & ~(1 << shift)) | ((value & 1) << shift));
}

void sceSdSetCoreAttr(u_short entry, u_short value)
{
	u_short param;
	short attr;
	u_short type;

	param = SD_P_ATTR | (entry & 1);
	attr = sceSdGetParam(param);
	type = entry & ~1;
	if (type == SD_C_SPDIF_MODE)
		SetSpdifMode(value);
	else if (type == SD_C_NOISE_CLK)
		sceSdSetParam(param,
		    (attr & ~(NOISE_CLOCK_MASK << NOISE_CLOCK_SHIFT))
		        | ((value & NOISE_CLOCK_MASK) << NOISE_CLOCK_SHIFT));
	else
		SetAttrBit(entry, value, attr);
}

u_short sceSdGetCoreAttr(u_short entry)
{
	u_short attr;

	attr = SD_CORE_REG(entry & 1, SD_R_ATTR);
	switch (entry & CORE_ATTR_MASK) {
	case SD_C_EFFECT_ENABLE:
		return (attr >> 7) & 1;
	case SD_C_IRQ_ENABLE:
		return (attr >> 6) & 1;
	case SD_C_MUTE_ENABLE:
		return (attr >> 14) & 1;
	case SD_C_NOISE_CLK:
		return (attr >> NOISE_CLOCK_SHIFT) & NOISE_CLOCK_MASK;
	case SD_C_SPDIF_MODE:
		return SpdifSettings;
	}
	return 0;
}
