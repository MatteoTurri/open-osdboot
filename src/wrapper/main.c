/*
 * The wrapper of osdboot.elf decrypts the program in place, copies it to its
 * load address and calls its entry point.
 */

#include <eetypes.h>
#include <eekernel.h>
#include <eeregs.h>
#include <libgraph.h>
#include "boot/dbg.h"

#ifdef WRAPPER_DEBUG
#include <stdio.h>
#define DPRINTF(args)   printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

#define IMAGE_ADDR      0x01000000  /* load address and entry point */
#define IMAGE_WORD_SIZE 4

/* Bounds of the encrypted image in bytes, excluding the key and delta. */
extern char image_start[], image_end[];

u_int wrapper_key[4] = { 0xdca1d6f1, 0xc3a239d9, 0x2714a53b, 0x94a87240 };
static const u_int wrapper_delta = 0x9e3779b9;

int btea(u_int *v, int n, u_int *k);

/* The wrapper has no constructors to run. */
void __main(void)
{}

int main(void)
{
	u_int *src, *dst;
	char *start, *end;
	int words, remaining;

#if OSDBOOT_DEBUG
	*GS_PMODE = SCE_GS_SET_PMODE(0, 0, 1, 0, 0, 0, 0);
	*GS_BGCOLOR = DBG_COLOR_WRAPPER;
#endif
	DPRINTF(("wrapper: image %08x-%08x\n", (u_int)image_start, (u_int)image_end));
	start = image_start;
	end = image_end;
	words = (end - start) / IMAGE_WORD_SIZE;
	btea((u_int *)start, words, wrapper_key);
	DPRINTF(("wrapper: %d words decrypted\n", words));

	src = (u_int *)start;
	dst = (u_int *)IMAGE_ADDR;
	remaining = words;
	while (remaining-- > 0) {
		*dst++ = *src++;
	}

	/* Make the copied code visible to instruction fetches. */
	FlushCache(WRITEBACK_DCACHE);
	FlushCache(INVALIDATE_ICACHE);
	((void (*)(void))IMAGE_ADDR)();
	return 0;
}

/* Keeps image accesses on their side of the barrier without flushing the caches. */
#define barrier()   __asm__ __volatile__ ("" : : : "memory")

/* Corrected Block TEA (XXTEA), the decryption of n words. */
#define MX ((z >> 5 ^ y << 2) + (y >> 3 ^ z << 4) ^ (sum ^ y) + (k[p & 3 ^ e] ^ z))

int btea(u_int *v, int n, u_int *k)
{
	u_int z, y = v[0], sum = 0, e;
	int p, q;

	barrier();

	q = 6 + 52 / n;
	sum = q * wrapper_delta;
	z = v[n - 1];
	while (sum != 0) {
		e = (sum >> 2) & 3;
		for (p = n - 1; p > 0; p--) {
			z = v[p - 1];
			y = v[p] -= MX;
		}
		z = v[n - 1];
		y = v[0] -= MX;
		sum -= wrapper_delta;
	}
	return 0;
}
