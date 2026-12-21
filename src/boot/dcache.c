/*
 * Writes the data cache back before the jump into the kernel: filling the
 * cache with the lines of a buffer larger than it pushes every dirty line
 * out to memory.
 */

#include <string.h>
#include "cpu.h"

static char dcache_buf[0x8000];

void dcache_flush(void)
{
	memset(dcache_buf, 0, sizeof(dcache_buf));
}
