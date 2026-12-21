/*
 * The "mem<n>:" devices: read-only files kept in memory, found by name in
 * tables mounted by the caller.
 */

#include <stdio.h>
#include <string.h>
#include <sifdev.h>
#include "fio.h"

#define MEM_MAXDIRS     10
#define MEM_MAXFILES    10

struct mem_file {
	int used;                   /* the slot holds an open file */
	int pos;
	struct mem_dir *unused_08;  /* unused, but part of the layout */
	struct mem_entry *entry;
};

static struct mem_dir *mem_dirs[MEM_MAXDIRS] = { NULL };

static struct mem_file mem_files[MEM_MAXFILES];

/* Returns the unit number. The caller owns the table and file data. */
int mem_mount(struct mem_dir *dir)
{
	int i;

	for (i = 0; i < MEM_MAXDIRS; i++) {
		if (mem_dirs[i] == NULL) {
			mem_dirs[i] = dir;
			return i;
		}
	}
	return -1;
}

int mem_umount(int unit, struct mem_dir *dir)
{
	if (unit < 0 || unit >= MEM_MAXDIRS || mem_dirs[unit] != dir) {
		return -1;
	}
	mem_dirs[unit] = NULL;
	return 0;
}

int mem_open(const char *name, int dev, int flags)
{
	struct mem_dir *dir;
	struct mem_file *f;
	int unit;
	int i;

	if (flags != SCE_RDONLY) {
		return -1;
	}
	unit = FIO_UNIT(dev);
	if (unit < 0 /* redundant as written */ || unit >= MEM_MAXDIRS || (dir = mem_dirs[unit]) == NULL) {
		return -1;
	}
	for (i = 0; i < MEM_MAXFILES; i++) {
		if (mem_files[i].used == 0) {
			break;
		}
	}
	if (i >= MEM_MAXFILES) {
		return -1;
	}
	f = &mem_files[i];
	if (*name == '/') {
		name++;
	}
	for (i = 0; i < dir->count; i++) {
		if (strcmp(dir->entries[i].name, name) == 0) {
			break;
		}
	}
	if (i >= dir->count) {
		return -1;
	}
	f->used = 1;
	f->entry = &dir->entries[i];
	f->unused_08 = dir;
	f->pos = 0;
	return f - mem_files;
}

void mem_close(int fd)
{
	if (fd >= 0 && fd < MEM_MAXFILES) {
		mem_files[fd].used = 0;
	}
}

int mem_read(int fd, void *buf, int len)
{
	struct mem_file *f;
	int n;

	if (fd < 0 || fd >= MEM_MAXFILES) {
		return -1;
	}
	f = &mem_files[fd];
	n = f->entry->size - f->pos;
	if (len < n) {
		n = len;
	}
	memcpy(buf, f->entry->data + f->pos, n);
	f->pos += n;
	return n;
}

int mem_write(int fd, const void *buf, int len)
{
	return -1;
}

int mem_lseek(int fd, int offset, int whence)
{
	struct mem_file *f;
	int pos;

	if (fd < 0 || fd >= MEM_MAXFILES) {
		return -1;
	}
	f = &mem_files[fd];
	switch (whence) {
	case SCE_SEEK_SET:
		pos = offset;
		break;
	case SCE_SEEK_CUR:
		f->pos += offset; /* NOTE: bug: a failed relative seek leaves the position out of range */
		pos = f->pos;
		break;
	case SCE_SEEK_END:
		pos = f->entry->size + offset;
		break;
	default:
		return -1;
	}
	if (pos < 0 || pos > f->entry->size) {
		return -1;
	}
	f->pos = pos;
	return pos;
}
