/* libsd: the effect of a core, its reverb type, depth, delay and feedback. */

#include "sdpriv.h"

u_int EffectAddr[2];

/* the registers of each reverb type */
/* clang-format off */
static EffectParams EffectPresets[SD_REV_MODE_MAX] = {
	{   /* SD_REV_MODE_OFF */
		0,
		0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
		0x0000, 0x0000, 0x0001, 0x0001, 0x0000, 0x0000, 0x0000, 0x0000,
		0x0000, 0x0000, 0x0001, 0x0001, 0x0000, 0x0000, 0x0000, 0x0000,
		0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
	},
	{   /* SD_REV_MODE_ROOM */
		0,
		0x007d, 0x005b, 0x6d80, 0x54b8, 0xbed0, 0x0000, 0x0000, 0xba80,
		0x5800, 0x5300, 0x04d6, 0x0333, 0x03f0, 0x0227, 0x0374, 0x01ef,
		0x0336, 0x01b7, 0x0335, 0x01b6, 0x0334, 0x01b5, 0x0334, 0x01b5,
		0x0334, 0x01b5, 0x01b4, 0x0136, 0x00b8, 0x005c, 0x8000, 0x8000,
	},
	{   /* SD_REV_MODE_STUDIO_A */
		0,
		0x0033, 0x0025, 0x70f0, 0x4fa8, 0xbce0, 0x4410, 0xc0f0, 0x9c00,
		0x5280, 0x4ec0, 0x03e4, 0x031b, 0x03a4, 0x02af, 0x0372, 0x0266,
		0x031c, 0x025d, 0x025c, 0x018e, 0x022f, 0x0135, 0x01d2, 0x00b7,
		0x018f, 0x00b5, 0x00b4, 0x0080, 0x004c, 0x0026, 0x8000, 0x8000,
	},
	{   /* SD_REV_MODE_STUDIO_B */
		0,
		0x00b1, 0x007f, 0x70f0, 0x4fa8, 0xbce0, 0x4510, 0xbef0, 0xb4c0,
		0x5280, 0x4ec0, 0x0904, 0x076b, 0x0824, 0x065f, 0x07a2, 0x0616,
		0x076c, 0x05ed, 0x05ec, 0x042e, 0x050f, 0x0305, 0x0462, 0x02b7,
		0x042f, 0x0265, 0x0264, 0x01b2, 0x0100, 0x0080, 0x8000, 0x8000,
	},
	{   /* SD_REV_MODE_STUDIO_C */
		0,
		0x00e3, 0x00a9, 0x6f60, 0x4fa8, 0xbce0, 0x4510, 0xbef0, 0xa680,
		0x5680, 0x52c0, 0x0dfb, 0x0b58, 0x0d09, 0x0a3c, 0x0bd9, 0x0973,
		0x0b59, 0x08da, 0x08d9, 0x05e9, 0x07ec, 0x04b0, 0x06ef, 0x03d2,
		0x05ea, 0x031d, 0x031c, 0x0238, 0x0154, 0x00aa, 0x8000, 0x8000,
	},
	{   /* SD_REV_MODE_HALL */
		0,
		0x01a5, 0x0139, 0x6000, 0x5000, 0x4c00, 0xb800, 0xbc00, 0xc000,
		0x6000, 0x5c00, 0x15ba, 0x11bb, 0x14c2, 0x10bd, 0x11bc, 0x0dc1,
		0x11c0, 0x0dc3, 0x0dc0, 0x09c1, 0x0bc4, 0x07c1, 0x0a00, 0x06cd,
		0x09c2, 0x05c1, 0x05c0, 0x041a, 0x0274, 0x013a, 0x8000, 0x8000,
	},
	{   /* SD_REV_MODE_SPACE */
		0,
		0x033d, 0x0231, 0x7e00, 0x5000, 0xb400, 0xb000, 0x4c00, 0xb000,
		0x6000, 0x5400, 0x1ed6, 0x1a31, 0x1d14, 0x183b, 0x1bc2, 0x16b2,
		0x1a32, 0x15ef, 0x15ee, 0x1055, 0x1334, 0x0f2d, 0x11f6, 0x0c5d,
		0x1056, 0x0ae1, 0x0ae0, 0x07a2, 0x0464, 0x0232, 0x8000, 0x8000,
	},
	{   /* SD_REV_MODE_ECHO */
		0,
		0x0003, 0x0003, 0x7fff, 0x7fff, 0x0000, 0x0000, 0x0000, 0x8100,
		0x0000, 0x0000, 0x1ffd, 0x0ffd, 0x1009, 0x0009, 0x0000, 0x0000,
		0x1009, 0x0009, 0x1fff, 0x1fff, 0x1ffe, 0x1ffe, 0x1ffe, 0x1ffe,
		0x1ffe, 0x1ffe, 0x1008, 0x1004, 0x0008, 0x0004, 0x8000, 0x8000,
	},
	{   /* SD_REV_MODE_DELAY */
		0,
		0x0003, 0x0003, 0x7fff, 0x7fff, 0x0000, 0x0000, 0x0000, 0x0000,
		0x0000, 0x0000, 0x1ffd, 0x0ffd, 0x1009, 0x0009, 0x0000, 0x0000,
		0x1009, 0x0009, 0x1fff, 0x1fff, 0x1ffe, 0x1ffe, 0x1ffe, 0x1ffe,
		0x1ffe, 0x1ffe, 0x1008, 0x1004, 0x0008, 0x0004, 0x8000, 0x8000,
	},
	{   /* SD_REV_MODE_PIPE */
		0,
		0x0017, 0x0013, 0x70f0, 0x4fa8, 0xbce0, 0x4510, 0xbef0, 0x8500,
		0x5f80, 0x54c0, 0x0371, 0x02af, 0x02e5, 0x01df, 0x02b0, 0x01d7,
		0x0358, 0x026a, 0x01d6, 0x011e, 0x012d, 0x00b1, 0x011f, 0x0059,
		0x01a0, 0x00e3, 0x0058, 0x0040, 0x0028, 0x0014, 0x8000, 0x8000,
	},
};
/* clang-format on */

/* the bits of EffectParams.mask that the delay and the feedback of an echo or
   a delay set: same_l_dst, same_r_dst, comb1_l_src, same_l_src, apf1_l_dst,
   apf1_r_dst, and wall_vol */
#define DELAY_REGS      ((1 << 10) | (1 << 11) | (1 << 12) | (1 << 16) | (1 << 26) | (1 << 27))
#define FEEDBACK_REGS   (1 << 7)

static void CopyParams(u_char *dst, u_char *src, int n)
{
	while (n--)
		*dst++ = *src++;
}

void sceSdGetEffectAttr(int core, sceSdEffectAttr *attr)
{
	attr->core = core;
	attr->mode = EffectAttr[core].mode;
	attr->delay = EffectAttr[core].delay;
	attr->feedback = EffectAttr[core].feedback;
	attr->depth_L = EffectAttr[core].depth_L;
	attr->depth_R = EffectAttr[core].depth_R;
}

/* Sets the effect with the core's reverb temporarily disabled.
 * SD_REV_MODE_CLEAR_WA clears the new work area and, if reverb was on,
 * the old one. Returns 0, or -1 for an unknown type. */
int sceSdSetEffectAttr(int core, sceSdEffectAttr *attr)
{
	EffectParams params;
	int old_mode;
	int clear;
	int on;
	int set;
	int full;
	int mode;
	int delay;
	int feedback;
	u_int size;
	u_int eea;

	clear = 0;
	on = 0;
	old_mode = 0;
	set = 0;
	params.mask = 0;
	mode = attr->mode;
	if (mode & SD_REV_MODE_CLEAR_WA) {
		mode &= ~SD_REV_MODE_CLEAR_WA;
		clear = 1;
		old_mode = EffectAttr[core].mode;
	}
	if ((u_int)mode >= SD_REV_MODE_MAX)
		return -1;

	EffectAttr[core].mode = mode;
	eea = GetEEA(core);
	size = (EffectSizes[mode] << 3) - 1;
	EffectAddr[core] = eea - size;
	CopyParams((u_char *)&params, (u_char *)&EffectPresets[EffectAttr[core].mode], sizeof(params));
	/* reload all registers even if the type is unchanged */
	full = 1;
	switch (mode) {
	case SD_REV_MODE_ECHO:
		EffectAttr[core].delay = EffectAttr[core].feedback = 0x80;
		break;
	case SD_REV_MODE_DELAY:
		EffectAttr[core].feedback = 0;
		EffectAttr[core].delay = 0x80;
		break;
	default:
		EffectAttr[core].delay = EffectAttr[core].feedback = 0;
		break;
	}

	switch (mode) {
	case SD_REV_MODE_ECHO:
	case SD_REV_MODE_DELAY:
		set = 1;
		if (!full) { /* redundant as written */
			CopyParams((u_char *)&params, (u_char *)&EffectPresets[EffectAttr[core].mode], sizeof(params));
			params.mask = DELAY_REGS;
		}
		delay = attr->delay;
		EffectAttr[core].delay = delay;
		params.same_l_dst = ((delay + 1) << 6) - params.apf1_size;
		params.same_r_dst = ((delay + 1) << 5) - params.apf2_size;
		params.comb1_l_src = params.comb1_r_src + ((delay + 1) << 5);
		params.same_l_src = params.same_r_src + ((delay + 1) << 5);
		params.apf1_l_dst = params.apf2_l_dst + ((delay + 1) << 5);
		params.apf1_r_dst = params.apf2_r_dst + ((delay + 1) << 5);
		break;
	}
	switch (mode) {
	case SD_REV_MODE_ECHO:
	case SD_REV_MODE_DELAY:
		if (!full) { /* redundant as written */
			if (!set) {
				CopyParams((u_char *)&params, (u_char *)&EffectPresets[EffectAttr[core].mode],
				    sizeof(params));
				params.mask = FEEDBACK_REGS;
			} else {
				params.mask |= FEEDBACK_REGS;
			}
		}
		feedback = attr->feedback;
		EffectAttr[core].feedback = feedback;
		params.wall_vol = feedback * 0x102;
		break;
	}

	if (full) {
		on = (SD_REGS(core, SD_R_ATTR) >> 7) & 1;
		if (on)
			SD_REGS(core, SD_R_ATTR) &= ~SD_ATTR_EFFECT;
	}
	if (on && clear)
		sceSdClearEffectWorkArea(core, 0, old_mode);
	SD_VOL_REGS(core, SD_R_EVOLL) = attr->depth_L;
	EffectAttr[core].depth_L = attr->depth_L;
	SD_VOL_REGS(core, SD_R_EVOLR) = attr->depth_R;
	EffectAttr[core].depth_R = attr->depth_R;
	SetEffectRegs(core, &params);
	if (full) {
		SD_CORE_REG(core, SD_R_ESA) = EffectAddr[core] >> 17;
		SD_CORE_REG(core, SD_R_ESA + 2) = EffectAddr[core] >> 1;
	}
	if (clear)
		sceSdClearEffectWorkArea(core, 0, mode);
	if (full && on)
		SD_REGS(core, SD_R_ATTR) |= SD_ATTR_EFFECT;
	return 0;
}

/* Returns the end of the effect area of core, in bytes. */
u_int GetEEA(int core)
{
	return (SD_REGS(core, SD_R_EEA) << 17) | 0x1ffff;
}
