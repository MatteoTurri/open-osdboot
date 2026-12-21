/* The boot of the IOP: what the reset code (UDNL) hands LOADCORE. */

#ifndef IOP_IOPBOOT_H
#define IOP_IOPBOOT_H

#include <types.h>
#include <sysmem.h>

#define MB_SHIFT            20
/* At the 8 MB limit QueryMemSize() can fall one block short. */
#define MEM_SIZE_MB()       ((QueryMemSize() + SYSMEM_BLOCK) >> MB_SHIFT)

/* the parameters of the boot of the IOP, which the reset code passes */
typedef struct {
	u_int memsize;              /* in MB */
	u_int bootmode;
	const char *command;
	void *start;                /* where SYSMEM goes; to LOADCORE, its text: its export table */
	void *ioprp;
	u_int ioprp_size;
	u_int nmodules;
	void **moddata;             /* the images of the modules, then 0 */
} boot_params;

#endif /* IOP_IOPBOOT_H */
