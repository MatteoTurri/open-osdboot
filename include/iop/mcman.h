/* mcman: the memory cards on the controller ports, their file system and their raw blocks. */

#ifndef IOP_MCMAN_H
#define IOP_MCMAN_H

#include <types.h>
#include <loadcore.h>

/* the results of the calls */
#define sceMcResSucceed         0
#define sceMcResChangedCard     -1      /* another card, or one inserted again */
#define sceMcResNoFormat        -2
#define sceMcResFullDevice      -3
#define sceMcResNoEntry         -4
#define sceMcResDeniedPermit    -5
#define sceMcResNotEmpty        -6
#define sceMcResUpLimitHandle   -7
#define sceMcResFailReplace     -8      /* a bad block could not be replaced */
/* below -9: the card failed or cannot be used; its open files and cached clusters are dropped */

/* the types of card */
#define sceMcTypeNoCard         0
#define sceMcTypePS1            1
#define sceMcTypePS2            2
#define sceMcTypePDA            3

/* McGetDir and McChDir */
#define MC_PATH_SIZE        1024
#define MC_GETDIR_FLAGS     0xffff
#define MC_GETDIR_NEXT      1

/* the attributes of an entry */
#define sceMcFileAttrReadable   0x0001
#define sceMcFileAttrWriteable  0x0002
#define sceMcFileAttrExecutable 0x0004
#define sceMcFileAttrDupProhibit 0x0008
#define sceMcFileAttrFile       0x0010
#define sceMcFileAttrSubdir     0x0020
#define sceMcFileCreateDir      0x0040
#define sceMcFileAttrClosed     0x0080
#define sceMcFileCreateFile     0x0200
#define sceMcFile0400           0x0400
#define sceMcFileAttrPDAExec    0x0800
#define sceMcFileAttrPS1        0x1000
#define sceMcFileAttrHidden     0x2000
#define sceMcFileAttrExists     0x8000

/* what McSetFileInfo sets */
#define sceMcFileInfoCreate     0x01
#define sceMcFileInfoModify     0x02
#define sceMcFileInfoAttr       0x04

typedef struct {
	u_char Resv2;
	u_char Sec;
	u_char Min;
	u_char Hour;
	u_char Day;
	u_char Month;
	u_short Year;
} sceMcStDateTime;

/* a directory entry, as McGetDir gives it and McSetFileInfo takes it */
typedef struct {
	sceMcStDateTime _Create;
	sceMcStDateTime _Modify;
	u_int FileSizeByte;
	u_short AttrFile;
	u_short Reserve1;
	u_int Reserve2;
	u_int PdaAplNo;
	u_char EntryName[32];
} sceMcTblGetDir;

int McDetectCard(int port, int slot);
int McOpen(int port, int slot, const u_char *filename, int flags);
int McClose(int fd);
int McRead(int fd, void *buf, int length);
int McWrite(int fd, void *buf, int length);
int McSeek(int fd, int offset, u_int origin);
int McFormat(int port, int slot);
int McGetDir(int port, int slot, const u_char *dirname, int flags, int maxent, sceMcTblGetDir *info);
int McDelete(int port, int slot, const u_char *filename, int flags);
int McFlush(int fd);
int McChDir(int port, int slot, const u_char *newdir, u_char *currentdir);
int McSetFileInfo(int port, int slot, const u_char *filename, sceMcTblGetDir *info, int flags);
/* the raw pages of a PS2 card */
int McEraseBlock(int port, int slot, int block, void **pagebuf, void *eccbuf);
int McReadPage(int port, int slot, int page, void *buf);
int McWritePage(int port, int slot, int page, void *pagebuf, void *eccbuf);
void McDataChecksum(void *buf, void *ecc);
int McDetectCard2(int port, int slot);
int McGetFormat(int port, int slot);
int McGetEntSpace(int port, int slot, const u_char *dirname);
/* moves the data of the blocks found bad to the spare ones */
int McReplaceBadBlock(void);
int McCloseAll(void);
/* the slots of a port: more than one behind a multitap */
int McGetSlotMax(int port);
int McUnformat(int port, int slot);
int McRetOnly(int fd);
int McGetFreeClusters(int port, int slot);
int McGetMcType(int port, int slot);
/* whether PS1 cards may be used */
void McSetPS1CardFlag(int flag);
ModuleInfo *McGetModuleInfo(void);
int McGetCardSpec(int port, int slot, short *pagesize, short *blocksize, int *cardsize, u_char *flags);
int McCheckBlock(int port, int slot, int block);
/* the semaphore that keeps the calls of mcman one at a time */
int McGetIoSema(void);
int McTestFastRead(int port, int slot, int page);
int McGetSio2Version(void);    /* 2.27 only */

#endif /* IOP_MCMAN_H */
