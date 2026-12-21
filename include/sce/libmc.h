/* libmc: memory card access through the mcserv RPC server. */

#ifndef SCE_LIBMC_H
#define SCE_LIBMC_H

#include <eetypes.h>

/* sceMcSync results */
#define sceMcExecIdle   -1
#define sceMcExecRun    0
#define sceMcExecFinish 1

/* request results */
#define sceMcResSucceed       0
#define sceMcResChangedCard   -1
#define sceMcResNoFormat      -2
#define sceMcResFullDevice    -3
#define sceMcResNoEntry       -4
#define sceMcResDeniedPermit  -5
#define sceMcResNotEmpty      -6
#define sceMcResUpLimitHandle -7

/* sceMcInit results */
#define sceMcIniSucceed     0
#define sceMcIniErrKernel   -101
#define sceMcIniOldMcserv   -120
#define sceMcIniOldMcman    -121

/* errors of the library itself */
#define sceMcErrUnbind      -100    /* sceMcInit has not bound the server */
#define sceMcErrSemapho     -200    /* the previous call has not been synced */
#define sceMcErrNullStr     -210    /* empty file name */

/* sceMcGetInfo card types */
#define sceMcTypeNoCard 0
#define sceMcTypePS1    1
#define sceMcTypePS2    2
#define sceMcTypePDA    3

/* sceMcSetFileInfo valid flags */
#define sceMcFileInfoCreate 0x01
#define sceMcFileInfoModify 0x02
#define sceMcFileInfoAttr   0x04

/* functions as reported by sceMcSync */
#define sceMcFuncNoCardInfo 1
#define sceMcFuncNoOpen     2
#define sceMcFuncNoClose    3
#define sceMcFuncNoSeek     4
#define sceMcFuncNoRead     5
#define sceMcFuncNoWrite    6
#define sceMcFuncNoFlush    10
#define sceMcFuncNoMkdir    11
#define sceMcFuncNoChDir    12
#define sceMcFuncNoGetDir   13
#define sceMcFuncNoFileInfo 14
#define sceMcFuncNoDelete   15
#define sceMcFuncNoFormat   16
#define sceMcFuncNoUnformat 17
#define sceMcFuncNoEntSpace 18
#define sceMcFuncNoRename   19
#define sceMcFuncChgPrior   20
#define sceMcFuncSlotMax    21

#define sceMcFileAttrSubdir 0x0020
#define sceMcFileCreateDir  0x0040

typedef struct {
	u_char Resv2;
	u_char Sec;
	u_char Min;
	u_char Hour;
	u_char Day;
	u_char Month;
	u_short Year;
} sceMcStDateTime;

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

int sceMcInit(void);
int sceMcGetInfo(int port, int slot, int *type, int *free, int *format);
int sceMcOpen(int port, int slot, const char *name, int mode);
int sceMcClose(int fd);
int sceMcSeek(int fd, int offset, int mode);
int sceMcRead(int fd, void *buff, int size);
int sceMcWrite(int fd, const void *buff, int size);
int sceMcFlush(int fd);
int sceMcMkdir(int port, int slot, const char *name);
int sceMcChdir(int port, int slot, const char *newDir, char *curDir);
int sceMcGetDir(int port, int slot, const char *name, u_int mode, int maxent, sceMcTblGetDir *table);
int sceMcSetFileInfo(int port, int slot, const char *name, const sceMcTblGetDir *info, u_int valid);
int sceMcDelete(int port, int slot, const char *name);
int sceMcFormat(int port, int slot);
int sceMcUnformat(int port, int slot);
int sceMcGetEntSpace(int port, int slot, const char *path);
int sceMcRename(int port, int slot, const char *oldName, const char *newName);
int sceMcChangeThreadPriority(int level);
int sceMcGetSlotMax(int port);
int sceMcSync(int mode, int *cmd, int *result);

#endif /* SCE_LIBMC_H */
