/* heaplib: heaps in blocks of the IOP's memory. */

#ifndef IOP_HEAPLIB_H
#define IOP_HEAPLIB_H

#include <types.h>

/* the modes of CreateHeap */
#define HEAP_AUTO_EXTEND    1       /* more blocks as the heap fills */
#define HEAP_ALLOC_LAST     2       /* its blocks from the top of the memory */

void *CreateHeap(int heapblocksize, int flag);
void DeleteHeap(void *heap);
void *AllocHeapMemory(void *heap, u_int nbytes);
int FreeHeapMemory(void *heap, void *ptr);
int HeapTotalFreeSize(void *heap);

#endif /* IOP_HEAPLIB_H */
