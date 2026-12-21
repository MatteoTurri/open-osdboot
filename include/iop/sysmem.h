/* sysmem: the IOP's memory. */

#ifndef IOP_SYSMEM_H
#define IOP_SYSMEM_H

#include <types.h>

/* SYSMEM allocates blocks of 256 bytes. */
#define SYSMEM_BLOCK_SHIFT  8
#define SYSMEM_BLOCK        (1 << SYSMEM_BLOCK_SHIFT)
#define BLOCK_TOP(addr)     ((addr) >> SYSMEM_BLOCK_SHIFT << SYSMEM_BLOCK_SHIFT)

/* the mode of AllocSysMemory() */
#define ALLOC_FIRST         0       /* the lowest block that is large enough */
#define ALLOC_LAST          1       /* the highest block that is large enough */
#define ALLOC_ADDRESS       2       /* the block at ptr */

void *AllocSysMemory(int mode, int size, void *ptr);
int FreeSysMemory(void *ptr);
/* the start and the size of the block that holds ptr */
void *QueryBlockTopAddress(void *ptr);
int QueryBlockSize(void *ptr);
/* the size of the IOP's memory, in bytes */
u_int QueryMemSize(void);

/* printf to the console of the kernel */
int Kprintf(const char *format, ...);

#endif /* IOP_SYSMEM_H */
