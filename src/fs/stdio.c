/*
 * Read-only stdio for zlib. Each FILE pointer is a FIO handle.
 */

#include <stdio.h>
#include "fio.h"

FILE *fopen(const char *path, const char *mode)
{
	return (FILE *)fio_fopen(path, mode);
}

int ftell(FILE *f)
{
	return fio_lseek((FIO *)f, 0, SEEK_CUR);
}

size_t fread(void *buf, size_t size, size_t n, FILE *f)
{
	int len;

	len = fio_read((FIO *)f, buf, n * size);
	if (len <= 0) {
		return len; /* NOTE: bug: a negative read error becomes a large unsigned count */
	}
	return len / (int)size;
}

size_t fwrite(const void *buf, size_t size, size_t n, FILE *f)
{
	return -1;
}

int ferror(FILE *f)
{
	return 0;
}

int fclose(FILE *f)
{
	fio_close((FIO *)f);
	return 0;
}

int fflush(FILE *f)
{
	return 0;
}

int fputc(int c, FILE *f)
{
	return EOF;
}

int fseek(FILE *f, long offset, int whence)
{
	return fio_lseek((FIO *)f, offset, whence);
}

void rewind(FILE *f)
{
	fio_lseek((FIO *)f, 0, SEEK_SET);
}
