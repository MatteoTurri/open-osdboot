/* modload: loading, starting, stopping and unloading the modules of the IOP. */

#ifndef IOP_MODLOAD_H
#define IOP_MODLOAD_H

#include <types.h>
#include <loadcore.h>

/*
 * Starts the IOP again from the boot ROM; with a command, the updater it
 * names is loaded and run once the modules of the boot ROM are up.
 */
int ReBootStart(const char *command, u_int flags);

/* the flags of ReBootStart() */
#define REBOOT_KEEP_SSBUS       0x00000001  /* leave the SSBUS registers as they are */
#define REBOOT_KEEP_CACHE       0x00000002  /* leave the cache control register as it is */
#define REBOOT_UPDATER_MASK     0x0000ff00  /* the kind of updater, passed on to the next boot */
#define REBOOT_VERBOSE          0x80000000  /* print the libraries terminated */

/* These return the id of the module, or an error. */
int LoadModuleAddress(const char *name, void *addr, int offset);
int LoadModule(const char *name);
int LoadStartModule(const char *name, int arglen, const char *args, int *result);
int StartModule(int modid, const char *name, int arglen, const char *args, int *result);
int LoadModuleBufferAddress(void *buffer, void *addr, int offset);
int LoadModuleBuffer(void *buffer);
/* Always returns KE_ERROR in this version. */
int LoadStartKelfModule(const char *name, int arglen, const char *args, int *result);

/* the functions SECRMAN gives the loader of encrypted modules */
typedef void *(*SecrCardBootFile_t)(int port, int slot, void *buffer);
typedef void *(*SecrDiskBootFile_t)(void *buffer);
typedef void (*SetLoadfileCallbacks_t)(void *callbacks);
/* whether a path names an encrypted module on a memory card, and its port and slot */
typedef int (*CheckKelfPath_t)(const char *path, int *port, int *slot);

void SetSecrmanCallbacks(SecrCardBootFile_t card, SecrDiskBootFile_t disk, SetLoadfileCallbacks_t loadfile);
void SetCheckKelfPathCallback(CheckKelfPath_t func);
void GetLoadfileCallbacks(CheckKelfPath_t *check, SetLoadfileCallbacks_t *loadfile);

/* 0 if modules may be loaded from the device of path: rom, host, cdrom or atfile */
int IsIllegalBootDevice(const char *path);

/* the ids of the modules, of those of a name; returns the number stored in list */
int GetModuleIdList(int *list, int size, int *count);
int GetModuleIdListByName(const char *name, int *list, int size, int *count);

typedef struct {
	char name[56];
	u_short version;
	u_short flags;                  /* MSTF_* of loadcore.h */
	int id;
	u_long entry_addr;
	u_long gp_value;
	u_long text_addr;
	u_long text_size;
	u_long data_size;
	u_long bss_size;
	u_long lreserve[2];
} ModuleStatus;

int ReferModuleStatus(int modid, ModuleStatus *status);

/*
 * The file functions LoadModuleWithOption() reads a module through; opt is
 * the funcopt of its option.
 */
typedef struct {
	int (*beforeOpen)(void *opt, const char *filename, int flag);
	int (*afterOpen)(void *opt, int fd);
	int (*close)(void *opt, int fd);
	/* the size of the largest relocation section, before they are read */
	int (*setBufSize)(void *opt, int fd, int nbyte);
	/* before each relocation section is read, an entry at a time */
	int (*beforeRead)(void *opt, int fd, int nbyte);
	int (*read)(void *opt, int fd, void *buf, int nbyte);
	int (*lseek)(void *opt, int fd, long offset, int whence);
	int (*getfsize)(void *opt, int fd);
} LDfilefunc;

typedef struct {
	char position;                  /* ALLOC_* of sysmem */
	char access;                    /* LDOPT_ACCESS_* */
	char creserved[2];
	void *distaddr;                 /* ALLOC_ADDRESS: the address, or an area of AllocLoadMemory() */
	int distoffset;                 /* 0: distaddr is the address; else the offset in the area */
	LDfilefunc *functable;          /* NULL: ioman's open, read, lseek and close */
	void *funcopt;
	int ireserved[3];
} LMWOoption;

/* how the file is read */
#define LDOPT_ACCESS_WHOLE      1   /* all at once into a buffer, then loaded */
#define LDOPT_ACCESS_SEEK       2   /* in place: the module, then each relocation section */
#define LDOPT_ACCESS_STREAM     4   /* in place, the relocations an entry at a time */

/* the offset in an area of AllocLoadMemory() that puts the module after the last one there */
#define LDOPT_OFFSET_NEXT       1

int LoadModuleWithOption(const char *name, const LMWOoption *option);
int StopModule(int modid, int arglen, const char *args, int *result);
int UnloadModule(int modid);
/* the id of the last module loaded of that name */
int SearchModuleByName(const char *name);
int SearchModuleByAddress(const void *addr);
int SelfStopModule(int arglen, const char *args, int *result);
/* Unloads the calling module and deletes the calling thread; it does not return. */
void SelfUnloadModule(void);

/* an area of memory modules can be loaded into one after the other */
void *AllocLoadMemory(int type, u_int size, void *addr);
int FreeLoadMemory(void *area);

#endif /* IOP_MODLOAD_H */
