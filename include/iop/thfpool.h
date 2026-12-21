/* thfpool: pools of memory blocks of a fixed size. */

#ifndef IOP_THFPOOL_H
#define IOP_THFPOOL_H

#include <types.h>

struct FplParam {
	u_int attr;
	u_int option;
	int blockSize;
	int numBlocks;
};

/* attr */
#define FA_THFIFO           0x000   /* the waiting threads in the order they came */
#define FA_THPRI            0x001   /* in the order of their priorities */
#define FA_MEMBTM           0x200   /* the pool at the top of the memory */

/* the state of a pool */
struct FplInfo {
	u_int attr;
	u_int option;
	int blockSize;
	int numBlocks;
	int freeBlocks;
	int numWaitThreads;
	int reserved[4];
};

int CreateFpl(struct FplParam *param);
int DeleteFpl(int fplid);
void *AllocateFpl(int fplid);
void *pAllocateFpl(int fplid);
void *ipAllocateFpl(int fplid);
int FreeFpl(int fplid, void *block);
int ReferFplStatus(int fplid, struct FplInfo *info);
int iReferFplStatus(int fplid, struct FplInfo *info);

#endif /* IOP_THFPOOL_H */
