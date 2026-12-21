/* The module formats shared by the boot loader and the resident loader. */

#ifndef IOP_MODULE_H
#define IOP_MODULE_H

#include <types.h>

/* the name and the version of a module, which the loader reads */
typedef struct _moduleinfo {
	const char *name;
	u_short version;
} ModuleInfo;

/* an executable image, as ProbeExecutableObject() finds it */
typedef struct {
	int type;                       /* EXEC_* */
	u_int entry;
	u_int gp;
	u_int text_start;
	u_int text_size;
	u_int data_size;
	u_int bss_size;
	u_int memsize;                  /* from the start of the text to the end of the bss */
	ModuleInfo *modinfo;            /* or -1 */
} FileInfo_t;

#define EXEC_COFF               1
#define EXEC_COFF_REL           2
#define EXEC_ELF                3
#define EXEC_IRX                4   /* relocatable ELF */

/* Space reserved for the module record immediately before its text. */
#define MODINFO_SIZE            0x30

/* BOOT_MODE_RESET after the updater runs */
#define RESET_UPDATE_DONE       3

#endif /* IOP_MODULE_H */
