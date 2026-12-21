/* libkernl 2340: the system calls of the C library. stdin, stdout and stderr go
 * to the debugger's TTY through DECI2; there is no file system here. */

#include <eekernel.h>
#include <eeregs.h>
#include <errno.h>
#include <stddef.h>
#include "libkernl_internal.h"

#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#define SELF_PID 1
#define VBLANK_MASK (1 << INTC_VBLANK_S)

/* newlib file status, with 64-bit sizes and times. */
struct stat {
	short st_dev;
	unsigned short st_ino;
	unsigned int st_mode;
	unsigned short st_nlink;
	unsigned short st_uid;
	unsigned short st_gid;
	short st_rdev;
	long st_size;
	long st_atime;
	long st_spare1;
	long st_mtime;
	long st_spare2;
	long st_ctime;
	long st_spare3;
	long st_blksize;
	long st_blocks;
	long st_spare4[2];
};

#define S_IFCHR 0020000

static int ttyinit = 0;

/* The IOP was reset: the TTY has to be opened again. */
void sceResetttyinit(void)
{
	ttyinit = 0;
}

/* Waits for the start of the next vertical blank. */
void VSync(void)
{
	volatile u_int *stat = INTC_STAT;

	*stat = VBLANK_MASK;
	while (!(*stat & VBLANK_MASK)) {
	}
	*stat = VBLANK_MASK;
}

/* The same, but also returns when the kernel's vsync flag is set; returns the
 * vsync count. Both are written by the kernel's handler. */
u_long VSync2(void)
{
	volatile u_int *stat;
	volatile int flag;
	volatile u_long count;

	flag = 0;
	SetVSyncFlag((int *)&flag, (u_long *)&count);
	stat = INTC_STAT;
	*stat = VBLANK_MASK;
	while (!(*stat & VBLANK_MASK) && !flag) {
	}
	*stat = VBLANK_MASK;
	return count;
}

#define INIT_TTY() \
    { \
        if (!ttyinit) { \
            if (!sceTtyInit()) { \
                return -1; \
            } \
            ttyinit = 1; \
        } \
    }

int write(int fd, const void *buf, size_t size)
{
	if (fd == STDOUT_FILENO || fd == STDERR_FILENO) {
		INIT_TTY();
		return sceTtyWrite(buf, size);
	}
	return -1;
}

int read(int fd, void *buf, size_t size)
{
	if (fd == STDIN_FILENO) {
		INIT_TTY();
		return sceTtyRead(buf, size);
	}
	return -1;
}

int open()
{
	errno = EIO;
	return -1;
}

int close(int fd)
{
	return -1;
}

int ioctl()
{
	return -1;
}

long lseek(int fd, long offset, int whence)
{
	return -1;
}

extern char _end[];

/* Grows the heap up to the end the kernel gives, with interrupts off. */
void *sbrk(size_t incr)
{
	static char *heap_ptr = _end;
	u_int ie;
	u_int status;
	char *end;
	char *prev;

	READ_STATUS(ie);
	ie &= STATUS_EIE;
	if (ie) {
		do {
			__asm__ volatile("di");
			__asm__ volatile("sync.p");
			READ_STATUS(status);
		} while (status & STATUS_EIE);
	}
	end = heap_ptr + incr;
	if ((char *)EndOfHeap() < end) {
		errno = ENOMEM;
		if (ie) {
			__asm__ volatile("ei");
		}
		return (void *)-1;
	}
	prev = heap_ptr;
	heap_ptr = end;
	if (ie) {
		__asm__ volatile("ei");
	}
	return prev;
}

int isatty(int fd)
{
	return 1;
}

int fstat(int fd, struct stat *st)
{
	st->st_mode = S_IFCHR;
	st->st_blksize = 0;
	return 0;
}

int getpid(void)
{
	return SELF_PID;
}

int kill(int pid, int sig)
{
	if (pid == SELF_PID) {
		Exit(sig);
	}
	return 0;
}

int stat(const char *path, struct stat *st)
{
	errno = EIO;
	return -1;
}

int unlink(const char *path)
{
	errno = EIO;
	return -1;
}
