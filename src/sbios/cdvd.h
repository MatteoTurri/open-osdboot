/* CD/DVD calls 176 to 195. */

#ifndef SBIOS_CDVD_H
#define SBIOS_CDVD_H

#include "sbios.h"

/* CD-DA streaming commands */
#define PS2CDVD_STREAM_START 1
#define PS2CDVD_STREAM_STOP  3
#define PS2CDVD_STREAM_SEEK  4
#define PS2CDVD_STREAM_INIT  5

#define SCECdSecS2048 0
#define SCECdSecS2328 1
#define SCECdSecS2340 2
#define SCECdSecS2352 0
#define SCECdSecS2368 1
#define SCECdSecS2448 2

struct sceCdRMode {
	u_char trycount;
	u_char spindlctrl;
	u_char datapattern; /* sector size, bit 7 selects CD-DA on reads */
	u_char pad;
};

#define SB_CDVD_CFG_OSD     1
#define SB_CDVD_CFG_BLKSIZE 15

struct sbr_cdvd_ready_arg {
	int mode;
};

struct sbr_cdvd_read_arg {
	u_int lbn;
	u_int sectors;
	void *buf;
	struct sceCdRMode *rmode;
};

struct sbr_cdvd_gettoc_arg {
	u_char *buf;
	int len;
	int media;
};

struct sbr_cdvd_rtc_arg {
	u_char stat;
	u_char second;
	u_char minute;
	u_char hour;

	u_char pad;
	u_char day;
	u_char month;
	u_char year;
};

struct sbr_cdvd_mmode_arg {
	int media;
};

struct sbr_cdvd_trayreq_arg {
	int req;
	int traycount;
};

typedef void (*sb_cdvd_powerhook)(void *arg);

struct sb_cdvd_powerhook_arg {
	sb_cdvd_powerhook func;
	void *arg;
};

struct sbr_cdvd_dastream_arg {
	u_int command;
	u_int lbn;
	int size;
	void *buf;
	struct sceCdRMode *rmode;
};

#define CDVD_SUBQ_SIZE 10

struct sbr_cdvd_readsubq_arg {
	int stat;
	u_char data[CDVD_SUBQ_SIZE];
	u_char reserved[2];
};

struct sbr_cdvd_config_arg {
	int dev;
	int mode;
	int blk;
	u_char *data;
	int stat;
};

struct sbr_cdvd_rcbyctl_arg {
	int param;
	int stat;
};

#endif /* SBIOS_CDVD_H */
