/* LOADFILE: the loaders and the private heap of loadelf. */

#ifndef LOADFILE_H
#define LOADFILE_H

int LoadElf(const char *file, int mode, const char *section, int *entry, int *gp);
int LoadKelf(const char *file, int mode, const char *section, int *entry, int *gp);

void *InitHeap(int type, int size);
void *HeapAlloc(int size);
void HeapFree(void *ptr);

#endif
