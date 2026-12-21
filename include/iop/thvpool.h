/* thvpool: pools of memory blocks of any size. */

#ifndef IOP_THVPOOL_H
#define IOP_THVPOOL_H

#include <types.h>

struct VplParam {
	u_int attr;
	u_int option;
	int size;
};

/* attr */
#define VA_THFIFO           0x000   /* the waiting threads in the order they came */
#define VA_THPRI            0x001   /* in the order of their priorities */
#define VA_MEMBTM           0x200   /* the pool at the top of the memory */

/* the state of a pool */
struct VplInfo {
	u_int attr;
	u_int option;
	int size;
	int freeSize;
	int numWaitThreads;
	int reserved[3];
};

int CreateVpl(struct VplParam *param);
int DeleteVpl(int vplid);
void *AllocateVpl(int vplid, int size);
void *pAllocateVpl(int vplid, int size);
void *ipAllocateVpl(int vplid, int size);
int FreeVpl(int vplid, void *block);
int ReferVplStatus(int vplid, struct VplInfo *info);
int iReferVplStatus(int vplid, struct VplInfo *info);

#endif /* IOP_THVPOOL_H */
