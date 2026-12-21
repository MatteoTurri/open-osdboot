/*
 * SB_SETGSCRT and SB_SETRGBYC: the video mode, set by the boot ROM's own
 * routines (the file ROMGSCRT), and the RGB or Y/C output of the AV port.
 */
#include "sbios.h"

#define ROMDIR_END (ROM_BASE + 0xffff)	/* the directory is in the first 64 KB */

/*
 * IOP memory, uncached: the word at 0x3c0 holds the address of the IOP's
 * settings, whose 16th byte has the video output in bit 0
 */
#define IOP_MEM(a)	(0xbc000000 + (a))
#define IOP_SETTINGS	(*(u_int *)IOP_MEM(0x3c0))

#define IOP_VIDEO_OFFSET 15
#define VIDEO_RGBYC 1
#define ROM_ALIGN(size) (((size) + 15) & ~15)

struct romgscrt {
	char unused_00[12]; /* unused, but part of the layout */
	void *set_mode;
	void *get_offsets;
};

struct sb_setgscrt_arg {
	int inter;
	int omode;
	int ffmode;
	int *dx1, *dy1, *dx2, *dy2;
};

struct sb_setrgbyc_arg {
	int rgbyc;
};

/*
 * An entry of the boot ROM's directory, which lists its files in order from
 * RESET, the first: the name is compared as two words and a halfword.
 */
struct romdir {
	char name[10];
	u_short extinfo_size;
	u_int size;
};

#define NAME_W0(n)	(((u_int *)(n))[0])
#define NAME_W1(n)	(((u_int *)(n))[1])
#define NAME_H4(n)	(((short *)(n))[4])

static u_int romdir_find(char *name);
static void rom_call(void *args, void *func);

int sbcall_setgscrt(struct sb_setgscrt_arg *arg)
{
	struct romgscrt *gscrt;
	struct {
		int inter, omode, ffmode;
	} mode;
	struct {
		int omode;
		int *dx1, *dy1, *dx2, *dy2;
	} offset;

	gscrt = (struct romgscrt *)romdir_find("ROMGSCRT");
	if (!gscrt)
		return -1;
	mode.inter = arg->inter;
	mode.omode = arg->omode;
	mode.ffmode = arg->ffmode;
	offset.omode = arg->omode;
	offset.dx1 = arg->dx1;
	offset.dy1 = arg->dy1;
	offset.dx2 = arg->dx2;
	offset.dy2 = arg->dy2;
	rom_call(&mode, gscrt->set_mode);
	rom_call(&offset, gscrt->get_offsets);
	return 0;
}

int sbcall_setrgbyc(struct sb_setrgbyc_arg *arg)
{
	u_int conf = IOP_SETTINGS;

	if (conf) {
		volatile u_char *video = (u_char *)IOP_MEM(conf + IOP_VIDEO_OFFSET);

		*video = (*video & ~VIDEO_RGBYC) | (arg->rgbyc & VIDEO_RGBYC);
	}
	return 0;
}

/*
 * Call a routine of the boot ROM with args, on a stack aligned to 16 bytes
 * below the caller's, where the registers it may change are kept in full
 * 128 bits.
 */
static void rom_call(void *args, void *func)
{
	__asm__ __volatile__(".set\tnoreorder\n\t"
	                     ".set\tnoat\n\t"
	                     "move\t$3, $29\n\t"
	                     "li\t$1, -16\n\t"
	                     "and\t$1, $1, $29\n\t"
	                     "addiu\t$29, $1, -0x200\n\t"
	                     "sq\t$3, 0x30($29)\n\t"
	                     "sq\t$8, 0x80($29)\n\t"
	                     "sq\t$9, 0x90($29)\n\t"
	                     "sq\t$10, 0xa0($29)\n\t"
	                     "sq\t$11, 0xb0($29)\n\t"
	                     "sq\t$12, 0xc0($29)\n\t"
	                     "sq\t$13, 0xd0($29)\n\t"
	                     "sq\t$14, 0xe0($29)\n\t"
	                     "sq\t$15, 0xf0($29)\n\t"
	                     "sq\t$16, 0x100($29)\n\t"
	                     "sq\t$17, 0x110($29)\n\t"
	                     "sq\t$18, 0x120($29)\n\t"
	                     "sq\t$19, 0x130($29)\n\t"
	                     "sq\t$20, 0x140($29)\n\t"
	                     "sq\t$21, 0x150($29)\n\t"
	                     "sq\t$22, 0x160($29)\n\t"
	                     "sq\t$23, 0x170($29)\n\t"
	                     "sq\t$24, 0x180($29)\n\t"
	                     "sq\t$25, 0x190($29)\n\t"
	                     "sq\t$26, 0x1a0($29)\n\t"
	                     "sq\t$27, 0x1b0($29)\n\t"
	                     "sq\t$28, 0x1c0($29)\n\t"
	                     "sq\t$30, 0x1e0($29)\n\t"
	                     "sq\t$31, 0x1f0($29)\n\t"
	                     "move\t$5, %1\n\t"
	                     "move\t$4, %0\n\t"
	                     "jalr\t$5\n\t"
	                     "nop\n\t"
	                     "lq\t$3, 0x30($29)\n\t"
	                     "lq\t$8, 0x80($29)\n\t"
	                     "lq\t$9, 0x90($29)\n\t"
	                     "lq\t$10, 0xa0($29)\n\t"
	                     "lq\t$11, 0xb0($29)\n\t"
	                     "lq\t$12, 0xc0($29)\n\t"
	                     "lq\t$13, 0xd0($29)\n\t"
	                     "lq\t$14, 0xe0($29)\n\t"
	                     "lq\t$15, 0xf0($29)\n\t"
	                     "lq\t$16, 0x100($29)\n\t"
	                     "lq\t$17, 0x110($29)\n\t"
	                     "lq\t$18, 0x120($29)\n\t"
	                     "lq\t$19, 0x130($29)\n\t"
	                     "lq\t$20, 0x140($29)\n\t"
	                     "lq\t$21, 0x150($29)\n\t"
	                     "lq\t$22, 0x160($29)\n\t"
	                     "lq\t$23, 0x170($29)\n\t"
	                     "lq\t$24, 0x180($29)\n\t"
	                     "lq\t$25, 0x190($29)\n\t"
	                     "lq\t$26, 0x1a0($29)\n\t"
	                     "lq\t$27, 0x1b0($29)\n\t"
	                     "lq\t$28, 0x1c0($29)\n\t"
	                     "lq\t$30, 0x1e0($29)\n\t"
	                     "lq\t$31, 0x1f0($29)\n\t"
	                     "move\t$29, $3\n\t"
	                     ".set\tat\n\t"
	                     ".set\treorder"
	    : /* no outputs */
	    : "r"(args), "r"(func));
}

/* RESET precedes the directory, so its padded size is the directory offset. */
static struct romdir *romdir_start(void)
{
	u_int off = 0;
	struct romdir *rd = (struct romdir *)ROM_BASE;

	do {
		if (NAME_W0(rd->name) == 0x45534552 /* "RESE" */
		    && NAME_W1(rd->name) == 0x54 /* "T" */
		    && NAME_H4(rd->name) == 0 && ROM_ALIGN(rd->size) == off)
			return rd;
		rd++;
		off += sizeof(*rd);
	} while ((u_int)rd <= ROMDIR_END);
	return 0;
}

/* the address of a file of the boot ROM, 0 if there is none */
static u_int romdir_find(char *name)
{
	struct romdir *rd;
	u_int addr = ROM_BASE;
	char key[12];
	int i;

	if ((rd = romdir_start()) == 0)
		return 0;
	((u_int *)key)[0] = ((u_int *)key)[1] = ((u_int *)key)[2] = 0;
	for (i = 0; i < (int)sizeof(key) && *name; i++)
		key[i] = *name++;
	while (NAME_W0(rd->name)) {
		if (NAME_W0(rd->name) == NAME_W0(key) && NAME_W1(rd->name) == NAME_W1(key)
		    && NAME_H4(rd->name) == NAME_H4(key))
			return addr;
		addr += ROM_ALIGN(rd->size);
		rd++;
	}
	return 0;
}
