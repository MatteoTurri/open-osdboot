/* loadcore: the libraries, the modules, the boot parameters and the caches. */

#ifndef IOP_LOADCORE_H
#define IOP_LOADCORE_H

#include <types.h>
#include <module.h>

/* start() can return a reboot handler with the end code in its low bits. */
#define MODULE_END_MASK         3
#define MODULE_END_CODE(ret)    ((ret) & MODULE_END_MASK)
#define MODULE_HANDLER(ret)     ((ret) & ~MODULE_END_MASK)

/* return values of a module's start() */
#define RESIDENT_END            0
#define NO_RESIDENT_END         1
#define REMOVABLE_RESIDENT_END  2

void FlushIcache(void);
void FlushDcache(void);
/* writes the cache control register of the IOP */
void SetCacheCtrl(u_int val);

/*
 * The head of the export table of a library, written in assembly: the entries
 * follow, and end with a zero word.
 */
struct _iop_library {
	struct _iop_library *next;      /* EXPORT_MAGIC while not registered */
	struct _libcaller *client;      /* the import tables linked to it */
	u_short version;
	u_short flags;                  /* the loader's */
	u_int name[2];                  /* 8 characters, padded with zeros */
	void *entry[0];
};

/* an import table: the stubs follow, two words each, and end with two zero words */
typedef struct _libcaller {
	u_int magic;
	struct _libcaller *client;  /* the next table linked to the same library */
	u_short version;
	u_short flags;              /* IMP_* */
	union {
		char text[8];           /* 8 characters, padded with zeros */
		u_int words[2];         /* the same, as the loader compares them */
	} name;
	u_int stubs[0];
} libcaller;

/* Returns the entries of the registered library with imp's name and major version, or NULL. */
void *QueryLibraryEntryTable(libcaller *imp);

int RegisterLibraryEntries(struct _iop_library *lib);
/* available through QueryLibraryEntryTable, excluded from automatic linking */
int RegisterNonAutoLinkEntries(struct _iop_library *lib);
int ReleaseLibraryEntries(struct _iop_library *lib);
/* the import tables in the size bytes at addr */
int LinkLibraryEntries(void *addr, int size);
int UnLinkLibraryEntries(void *addr, int size);
/*
 * When a reboot of the IOP calls the third entry of a library, the one that
 * ends it: its mode, kept in the library's flags.
 */
int SetRebootTimeLibraryHandlingMode(struct _iop_library *lib, int mode);
#define LIB_REBOOTMODE          0x06
#define LIB_REBOOT_DI           0x00    /* once the interrupts are off */
#define LIB_REBOOT_EI           0x02    /* before the interrupts are off; 0x04 and 0x06: both times */

/* a block of boot parameters: one header word, then len words */
typedef struct {
	u_short value;                  /* the parameter itself, for those of no more than 16 bits */
	u_char id;                      /* BOOT_MODE_* */
	u_char len;
	u_int data[0];
} bootmode_t;

/* the boot parameters of the EE's loader, and the bits of their second word */
#define BOOT_MODE_ILOADP        3
#define ILOADP_SIF_INIT         0x01    /* the SIF is set up by the EE */
#define ILOADP_NO_FILEIO        0x02    /* no file services for the EE */
/* the kind of boot, in the low byte of the value; the high byte gives the kind of updater */
#define BOOT_MODE_RESET         4
#define RESET_HARD              0
#define RESET_SOFT              1
#define RESET_UPDATE            2   /* with the command line of an updater */
#define RESET_KIND(value)       ((value) & 0xff)
#define RESET_UPDATER(value)    ((value) >> 8)
/* the command line; data: its address */
#define BOOT_MODE_CMD           5
/* the machine the IOP runs in */
#define BOOT_MODE_MACHINE       6
#define MACHINE_T10K            0x60    /* the development tool, in the value */
/* the clock of the system */
#define BOOT_MODE_CLOCK         7

/* the boot parameters of a kind, a block of words; NULL if there are none */
bootmode_t *QueryBootMode(int mode);
void RegisterBootMode(bootmode_t *b);

#define REBOOT_PRIO_DEFAULT 2
#define REBOOT_PRIO_LAST    3
typedef int (*RebootNotifyHandler)(void *next, int delayed);

/* Queues func until the modules have started. From the last priority on, calls it immediately. */
int AddRebootNotifyHandler(RebootNotifyHandler func, int priority, int *stat);

/* a module in memory: this record sits in the 0x30 bytes before its text */
typedef struct _ModuleInfo_t {
	struct _ModuleInfo_t *next;
	const char *name;
	u_short version;
	u_short flags;                  /* MSTF_* */
	int id;
	u_int entry;
	u_int gp;
	u_int text_start;
	u_int text_size;
	u_int data_size;
	u_int bss_size;
	u_int unused1;              /* unused, but part of the layout */
	u_int unused2;              /* unused, but part of the layout */
} ModuleInfo_t;

/* the state of a module, in the low four bits of its flags, and the other flags */
#define MSTF_LOADED             1
#define MSTF_STARTING           2
#define MSTF_RESIDENT           3
#define MSTF_STOPPING           4
#define MSTF_SELFSTOPPING       5
#define MSTF_STOPPED            6
#define MSTF_SELFSTOPPED        7
#define MSTF_STATE              0x000f  /* the bits of the state above */
#define MSTF_MASK(flags)        ((flags) & MSTF_STATE)
#define MSTF_REMOVABLE          0x0010  /* its start() returned REMOVABLE_RESIDENT_END */
#define MSTF_NOSYSALLOC         0x0020  /* in an area of AllocLoadMemory(), not a block of its own */

void RegisterModule(ModuleInfo_t *mi);
void ReleaseModule(ModuleInfo_t *mi);
/* the module whose text, data or bss holds addr; NULL if none */
ModuleInfo_t *SearchModuleCBByAddr(void *addr);

int ProbeExecutableObject(void *image, FileInfo_t *fi);
int LoadExecutableObject(void *image, FileInfo_t *fi);
void CopyModInfo(FileInfo_t *fi, ModuleInfo_t *mi);

/*
 * The data the loader keeps, which GetLoadcoreInternalData() hands to MODLOAD.
 * A reboot handler takes two words: the function, with its priority in bits
 * 0-1, and its gp; a zero word ends the list.
 */
typedef struct {
	struct _iop_library *let_next;  /* the registered libraries, the last one first */
	struct _iop_library *let_prev;
	struct _libcaller *mda_next;    /* the first two words of an import table, */
	struct _libcaller *mda_prev;    /* whose client starts the tables waiting for their library */
	ModuleInfo_t *image_info;       /* the modules, by address */
	int module_count;
	int module_index;               /* the id of the next module */
	u_int *reboot_handlers;         /* end of the list, NULL from the start of the last priority */
} lc_internals_t;

lc_internals_t *GetLoadcoreInternalData(void);

#endif /* IOP_LOADCORE_H */
