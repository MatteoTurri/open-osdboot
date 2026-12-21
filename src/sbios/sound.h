/* Sound calls 112 to 120 and 123.
 * Only the two register calls take their arguments directly. */

#ifndef SBIOS_SOUND_H
#define SBIOS_SOUND_H

#include "sbios.h"

#define SB_SOUND_INIT_HOT       1
#define SB_SOUND_CA_SPDIF_MODE  (5 << 1)
#define SD_SPDIF_COPY_PROHIBIT  0x80

struct sbr_sound_init_arg {
	int flag;
};

#define SB_SOUND_REG_MADR(core)    (0 + (core))
#define SB_SOUND_REG_BCR(core)     (2 + (core))
#define SB_SOUND_REG_BTCR(core)    (4 + (core))
#define SB_SOUND_REG_CHCR(core)    (6 + (core))
#define SB_SOUND_REG_MMIX(core)    (8 + (core))
#define SB_SOUND_REG_DMAMOD(core)  (10 + (core))
#define SB_SOUND_REG_MVOLL(core)   (12 + (core))
#define SB_SOUND_REG_MVOLR(core)   (14 + (core))
#define SB_SOUND_REG_EVOLL(core)   (16 + (core))
#define SB_SOUND_REG_EVOLR(core)   (18 + (core))
#define SB_SOUND_REG_AVOLL(core)   (20 + (core))
#define SB_SOUND_REG_AVOLR(core)   (22 + (core))
#define SB_SOUND_REG_BVOLL(core)   (24 + (core))
#define SB_SOUND_REG_BVOLR(core)   (26 + (core))

struct sb_sound_reg_arg {
	u_int idx;
	u_int data;
};

struct sbr_sound_coreattr_arg {
	u_int idx;
	u_int data;
};

struct sbr_sound_trans_arg {
	int channel;
	u_int mode;
	u_int addr;
	u_int size;
	u_int start_addr;
};

struct sbr_sound_trans_stat_arg {
	int channel;
	int flag;
};

typedef int (*sb_sound_trans_callback)(void *data, int channel);

struct sbr_sound_trans_callback_arg {
	int channel;
	sb_sound_trans_callback func;
	void *data;
	sb_sound_trans_callback oldfunc;
	void *olddata;
};

struct sbr_sound_remote_arg {
	int command;
	int args[126];
};

#endif /* SBIOS_SOUND_H */
