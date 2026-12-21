/* libcdvd: CD/DVD drive access. */

#ifndef SCE_LIBCDVD_H
#define SCE_LIBCDVD_H

#include <eetypes.h>

#define SCECdINIT       0x00
#define SCECdINoD       0x01
#define SCECdEXIT       0x05

/* sceCdDiskReady() */
#define SCECdNotReady   0x06

/* the commands of sceCdCallback() */
#define SCECdFuncStop   6

#define SCECdCD         1
#define SCECdDVD        2

/* sceCdGetDiskType() */
#define SCECdDETCT      0x01
#define SCECdPS2CD      0x12
#define SCECdPS2CDDA    0x13
#define SCECdPS2DVD     0x14

/* how a read goes */
typedef struct {
	u_char trycount;        /* the retries, 0 for 256 */
	u_char spindlctrl;
	u_char datapattern;     /* the sector size */
	u_char pad;
} sceCdRMode;

/* an element of the list sceCdReadChain() reads, which ends with lbn -1 */
typedef struct {
	u_int lbn;
	u_int sectors;
	u_int buffer;           /* an address in the EE's memory, or the IOP's with bit 0 set */
} sceCdRChain;

/* a file found by sceCdSearchFile() */
typedef struct {
	u_int lsn;
	u_int size;
	char name[16];
	u_char date[8];
	u_int flag;
} sceCdlFILE;

/* sceCdReadClock(): every field in BCD */
typedef struct {
	unsigned char stat;
	unsigned char second;
	unsigned char minute;
	unsigned char hour;
	unsigned char pad;
	unsigned char day;
	unsigned char month;
	unsigned char year;
} sceCdCLOCK;

int sceCdReadClock(sceCdCLOCK *rtc);

int sceCdInit(int init_mode);
int sceCdInitEeCB(int cb_prio, void *stack_addr, int stack_size);
int *sceCdCallback(void (*func)(int));
int *sceCdPOffCallback(void (*func)(void *), void *addr);
int sceCdSyncS(int mode);
int sceCdMmode(int media);
int sceCdGetDiskType(void);
int sceCdDiskReady(int mode);
int sceCdSync(int mode);
int sceCdStop(void);
int sceCdRM(char *buffer, u_int *stat);
int sceCdMV(u_char *buffer, u_int *stat);
int sceCdOpenConfig(int block, int mode, int nblocks, u_int *stat);
int sceCdReadConfig(void *buffer, u_int *stat);
int sceCdCloseConfig(u_int *stat);
int sceCdWriteConfig(const void *buffer, u_int *stat);
int sceCdSearchFile(sceCdlFILE *fp, const char *name);
int sceCdApplySCmd(u_char cmd, const void *in, u_int in_size, void *out);
int sceCdApplyNCmd(u_char cmd, const void *in, u_int in_size);

#endif /* SCE_LIBCDVD_H */
