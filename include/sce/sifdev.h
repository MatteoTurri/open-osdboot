/* IOP file system calls (libkernl). */

#ifndef SCE_SIFDEV_H
#define SCE_SIFDEV_H

#define SCE_RDONLY 0x0001
#define SCE_WRONLY 0x0002
#define SCE_RDWR   0x0003
#define SCE_NBLOCK 0x0010
#define SCE_APPEND 0x0100
#define SCE_CREAT  0x0200
#define SCE_TRUNC  0x0400
#define SCE_NOWAIT 0x8000
#define SCE_NOWBDC 0x20000000   /* the caller wrote the data cache back itself */

#define SCE_SEEK_SET 0
#define SCE_SEEK_CUR 1
#define SCE_SEEK_END 2

/* sceIoctl() */
#define SCE_FS_EXECUTING 0x1    /* any request made with SCE_NOWAIT still running */

/* sceMount() */
#define SCE_MT_RDWR     0x00
#define SCE_MT_RDONLY   0x01

/* errors, returned negated */
#define SCE_ENXIO       6
#define SCE_EBADF       9
#define SCE_ENODEV      19
#define SCE_EINVAL      22
#define SCE_EMFILE      24

#define SCE_EBINDMISS       0x10000
#define SCE_ECALLMISS       0x10001
#define SCE_ETYPEMISS       0x10002
#define SCE_ELOADMISS       0x10003
#define SCE_EVERSIONMISS    0x10004

struct sce_stat {
	unsigned int st_mode;
	unsigned int st_attr;
	unsigned int st_size;
	unsigned char st_ctime[8];
	unsigned char st_atime[8];
	unsigned char st_mtime[8];
	unsigned int st_hisize;
	unsigned int st_private[6];
};

/* where sceSifLoadElf loaded a program */
typedef struct {
	unsigned int epc;
	unsigned int gp;
	unsigned int sp;
	unsigned int dummy;
} sceExecData;

struct sce_dirent {
	struct sce_stat d_stat;
	char d_name[256];
	void *d_private;
};

int sceOpen(const char *filename, int flag, ...);
int sceClose(int fd);
int sceRead(int fd, void *buf, int nbyte);
int sceWrite(int fd, const void *buf, int nbyte);
int sceLseek(int fd, int offset, int where);
int sceIoctl2(int fd, int request, void *argp, unsigned int arglen, void *bufp, unsigned int buflen);
int sceDopen(const char *dirname);
int sceDclose(int fd);
int sceDread(int fd, struct sce_dirent *buf);
int sceIoctl(int fd, int req, void *arg);
int sceRemove(const char *filename);
int sceMkdir(const char *dirname, int flag);
int sceRmdir(const char *dirname);
int sceGetstat(const char *name, struct sce_stat *buf);
int sceChstat(const char *name, struct sce_stat *buf, unsigned int cbit);
int sceFormat(const char *path, const char *blkdevname, void *arg, int arglen);
int sceRename(const char *oldname, const char *newname);
int sceChdir(const char *name);
int sceSync(const char *path, int flag);
int sceMount(const char *fsdevname, const char *blkdevname, int flag, void *arg, int arglen);
int sceUmount(const char *name);
long sceLseek64(int fd, long offset, int whence);
int sceDevctl(const char *devname, int cmd, void *arg, unsigned int arglen, void *bufp, unsigned int buflen);
int sceSymlink(const char *existing, const char *newname);
int sceReadlink(const char *path, char *buf, unsigned int bufsize);
int sceFsInit(void);
int sceFsReset(void);
int *scePowerOffHandler(void (*func)(void *), void *addr);

#define SCE_SIF_TYPECHAR    0
#define SCE_SIF_TYPESHORT   1
#define SCE_SIF_TYPEINT     2

int sceSifLoadModule(const char *filename, int args, const char *argp);
int sceSifLoadModuleBuffer(const void *addr, int args, const char *argp);
int sceSifLoadStartModule(const char *filename, int args, const char *argp, int *result);
int sceSifLoadStartModuleBuffer(const void *addr, int args, const char *argp, int *result);
int sceSifLoadElf(const char *name, sceExecData *data);
int sceSifLoadElfPart(const char *name, const char *secname, sceExecData *data);
int sceSifStopModule(int modid, int args, const char *argp, int *result);
int sceSifUnloadModule(int modid);
int sceSifSearchModuleByName(const char *modulename);
int sceSifSearchModuleByAddress(const void *addr);
int sceSifLoadFileReset(void);

int sceSifResetIop(const char *arg, int mode);
int sceSifRebootIop(const char *img);
int sceSifSyncIop(void);

#endif /* SCE_SIFDEV_H */
