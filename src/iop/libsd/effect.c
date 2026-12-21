/* libsd: the registers of the effects, and the clearing of their work area. */

#include <kernel.h>
#include "sdpriv.h"

#define EFFECT_MODE_MASK    0xff
#define EFFECT_BAD_MODE     (-100)
#define EFFECT_IN_INTERRUPT (-101)
#define EFFECT_DMA_BUSY     (-200)

/* the addresses of the effect, pairs of registers */
#define SD_R_APF1_SIZE          0x2e4
#define SD_R_APF2_SIZE          0x2e8
#define SD_R_SAME_L_DST         0x2ec
#define SD_R_SAME_R_DST         0x2f0
#define SD_R_COMB1_L_SRC        0x2f4
#define SD_R_COMB1_R_SRC        0x2f8
#define SD_R_COMB2_L_SRC        0x2fc
#define SD_R_COMB2_R_SRC        0x300
#define SD_R_SAME_L_SRC         0x304
#define SD_R_SAME_R_SRC         0x308
#define SD_R_DIFF_L_DST         0x30c
#define SD_R_DIFF_R_DST         0x310
#define SD_R_COMB3_L_SRC        0x314
#define SD_R_COMB3_R_SRC        0x318
#define SD_R_COMB4_L_SRC        0x31c
#define SD_R_COMB4_R_SRC        0x320
#define SD_R_DIFF_L_SRC         0x324
#define SD_R_DIFF_R_SRC         0x328
#define SD_R_APF1_L_DST         0x32c
#define SD_R_APF1_R_DST         0x330
#define SD_R_APF2_L_DST         0x334
#define SD_R_APF2_R_DST         0x338
/* the volumes of the effect */
#define SD_R_IIR_VOL            0x774
#define SD_R_COMB1_VOL          0x776
#define SD_R_COMB2_VOL          0x778
#define SD_R_COMB3_VOL          0x77a
#define SD_R_COMB4_VOL          0x77c
#define SD_R_WALL_VOL           0x77e
#define SD_R_APF1_VOL           0x780
#define SD_R_APF2_VOL           0x782
#define SD_R_IN_COEF_L          0x784
#define SD_R_IN_COEF_R          0x786

/* start of each work area in units of 8 bytes from the base of a 512 KB area */
static int EffectStarts[SD_REV_MODE_MAX] = {
	0xfffe,
	0xfb28,
	0xfc18,
	0xf6f8,
	0xf204,
	0xea44,
	0xe128,
	0xcff8,
	0xcff8,
	0xf880,
};    /* unused, but part of the layout */

int EffectSizes[SD_REV_MODE_MAX] = {
	0x0002,
	0x04d8,
	0x03e8,
	0x0908,
	0x0dfc,
	0x15bc,
	0x1ed8,
	0x3008,
	0x3008,
	0x0780,
};

#define SET_ADDR(bit, reg, field) \
    if (all || (mask & (bit))) \
        SetEffectAddr(core, (reg) / 2, params->field)
#define SET_VOL(bit, reg, field) \
    if (all || (mask & (bit))) \
        SD_VOL_REGS(core, reg) = params->field

/* Writes the registers of the effect of core that the mask of params selects. */
void SetEffectRegs(int core, EffectParams *params)
{
	u_int mask;
	int all;

	mask = params->mask;
	all = mask == 0;
	SET_ADDR(1 << 0, SD_R_APF1_SIZE, apf1_size);
	SET_ADDR(1 << 1, SD_R_APF2_SIZE, apf2_size);
	SET_VOL(1 << 2, SD_R_IIR_VOL, iir_vol);
	SET_VOL(1 << 3, SD_R_COMB1_VOL, comb1_vol);
	SET_VOL(1 << 4, SD_R_COMB2_VOL, comb2_vol);
	SET_VOL(1 << 5, SD_R_COMB3_VOL, comb3_vol);
	SET_VOL(1 << 6, SD_R_COMB4_VOL, comb4_vol);
	SET_VOL(1 << 7, SD_R_WALL_VOL, wall_vol);
	SET_VOL(1 << 8, SD_R_APF1_VOL, apf1_vol);
	SET_VOL(1 << 9, SD_R_APF2_VOL, apf2_vol);
	SET_ADDR(1 << 10, SD_R_SAME_L_DST, same_l_dst);
	SET_ADDR(1 << 11, SD_R_SAME_R_DST, same_r_dst);
	SET_ADDR(1 << 12, SD_R_COMB1_L_SRC, comb1_l_src);
	SET_ADDR(1 << 13, SD_R_COMB1_R_SRC, comb1_r_src);
	SET_ADDR(1 << 14, SD_R_COMB2_L_SRC, comb2_l_src);
	SET_ADDR(1 << 15, SD_R_COMB2_R_SRC, comb2_r_src);
	SET_ADDR(1 << 16, SD_R_SAME_L_SRC, same_l_src);
	SET_ADDR(1 << 17, SD_R_SAME_R_SRC, same_r_src);
	SET_ADDR(1 << 18, SD_R_DIFF_L_DST, diff_l_dst);
	SET_ADDR(1 << 19, SD_R_DIFF_R_DST, diff_r_dst);
	SET_ADDR(1 << 20, SD_R_COMB3_L_SRC, comb3_l_src);
	SET_ADDR(1 << 21, SD_R_COMB3_R_SRC, comb3_r_src);
	SET_ADDR(1 << 22, SD_R_COMB4_L_SRC, comb4_l_src);
	SET_ADDR(1 << 23, SD_R_COMB4_R_SRC, comb4_r_src);
	SET_ADDR(1 << 24, SD_R_DIFF_L_SRC, diff_l_src);
	SET_ADDR(1 << 25, SD_R_DIFF_R_SRC, diff_r_src);
	SET_ADDR(1 << 26, SD_R_APF1_L_DST, apf1_l_dst);
	SET_ADDR(1 << 27, SD_R_APF1_R_DST, apf1_r_dst);
	SET_ADDR(1 << 28, SD_R_APF2_L_DST, apf2_l_dst);
	SET_ADDR(1 << 29, SD_R_APF2_R_DST, apf2_r_dst);
	SET_VOL(1 << 30, SD_R_IN_COEF_L, in_coef_l);
	SET_VOL(1 << 31, SD_R_IN_COEF_R, in_coef_r);
}

/* Clears the work area of the effect effect_mode at the end of the effect area
   of core, by voice transfers on channel. The transfer callback and handler of
   the channel are off meanwhile. Returns 0, or -100 for an unknown effect,
   -200 when the channel is busy, -101 inside an interrupt, -1 when a transfer
   fails. */
int sceSdClearEffectWorkArea(int core, int channel, int effect_mode)
{
	u_int mode;
	IntrCallback volatile callback;
	sceSdTransIntrHandler volatile handler;
	u_int size;
	u_int addr;
	u_int start;
	int more;
	int ret;
	u_int n;

	callback = NULL;
	handler = NULL;
	mode = effect_mode & EFFECT_MODE_MASK;
	if (mode >= SD_REV_MODE_MAX)
		return EFFECT_BAD_MODE;
	if (mode == SD_REV_MODE_OFF)
		return 0;
	if (DmaCtrl((channel << 4) | DMA_CHECK) != 0)
		return EFFECT_DMA_BUSY;
	if (QueryIntrContext())
		return EFFECT_IN_INTERRUPT;

	size = EffectSizes[mode] << 3;
	addr = GetEEA(core);
	start = 0;
	n = size - 1;
	addr = (addr - n) >> 1;
	if (size & (SD_DMA_BLOCK_BYTES - 1)) {
		size = (size >> SD_DMA_BLOCK_SHIFT) << SD_DMA_BLOCK_SHIFT;
		start = GetEEA(core);
		n = size - 1;
		start = (start - n) >> 1;
	}

	if (TransIntrHandlers[channel] != NULL) {
		handler = TransIntrHandlers[channel];
		TransIntrHandlers[channel] = NULL;
	}
	if (TransCallback[channel] != NULL) {
		callback = TransCallback[channel];
		TransCallback[channel] = NULL;
	}

	ret = 0;
	if (start != 0) {
		/* the part below the first whole block */
		if (sceSdVoiceTrans(channel, SD_TRANS_MODE_WRITE | SD_TRANS_BY_DMA, ZeroBuff, (u_char *)(addr << 1),
		        SD_DMA_BLOCK_BYTES)
		        < 0
		    || sceSdVoiceTransStatus(channel, SD_TRANS_STATUS_WAIT) < 0) {
			ret = -1;
			goto done;
		}
		addr = start;
	}
	more = 1;
	do {
		n = sizeof(ZeroBuff);
		if (size <= sizeof(ZeroBuff)) {
			n = size;
			more = 0;
		}
		if (sceSdVoiceTrans(channel, SD_TRANS_MODE_WRITE | SD_TRANS_BY_DMA, ZeroBuff, (u_char *)(addr << 1), n)
		        < 0
		    || sceSdVoiceTransStatus(channel, SD_TRANS_STATUS_WAIT) < 0) {
			ret = -1;
			break;
		}
		size -= sizeof(ZeroBuff);
		addr += sizeof(ZeroBuff) / 2;
	} while (more);
	if (ret < -1)                       /* redundant as written */
		ret = -1;

done:
	if (handler != NULL)
		TransIntrHandlers[channel] = handler;
	if (callback != NULL)
		TransCallback[channel] = callback;
	return ret;
}
