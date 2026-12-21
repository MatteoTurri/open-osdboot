/*
 * UDNL: the reset of the IOP with the modules of the image it carries. The
 * image is unpacked into memory, IOPBTCONF names the modules to start, and
 * SYSMEM and LOADCORE are loaded to boot the IOP from them.
 */

#include <types.h>
#include <sysmem.h>
#include <iopregs.h>
#include <intrman.h>
#include <sysclib.h>
#include <thbase.h>
#include "udnl.h"

/* the packed image of the modules (image.s), and the end of the module */
extern u_char image[], image_end[];
extern char _end[];

/* the header of the packed image: its size unpacked, the length unpacked, the key length, a word */
#define IMAGE_HEADER        16

/* how far a ROMDIR is searched for in an image read in */
#define IMAGE_SCAN          0x4000

#define ROM_IMAGE           0
#define PACKED_IMAGE        1
#define IMAGE_COUNT         2
#define CONF_NAME_SIZE      16
#define MAX_MODULES         256
#define INCLUDE_DIRECTIVE   "!include "
#define INCLUDE_LENGTH      (sizeof(INCLUDE_DIRECTIVE) - 1)

#define BLOCK_VALUE_MASK    0x7fffffff

/* QueryBlockSize(): the size of a block, negative if the block is free */
#define BLOCK_SIZE(size)    ((size) & BLOCK_VALUE_MASK)
/* QueryBlockTopAddress(): the address of a block, with the top bit set if the block is free */
#define BLOCK_ADDR(addr)    ((void *)((u_int)(addr) & BLOCK_VALUE_MASK))

/* an image of modules: [0] the boot ROM, [1] the image carried; the last ones are searched first */
struct ImageData {
	const char *filename;       /* NULL if there is none */
	int fd;                     /* unused, but part of the layout */
	int size;
	struct RomImgData stat;
};

static void *AllocMemory(int nbytes);
static void ScanImagesForFile(struct ImageData *images, int nimages, struct RomdirFileStat *stat, const char *filename);
static void ParseIOPBTCONF(struct ImageData *images, int nimages, struct RomdirFileStat *stat, boot_params *bp);
static struct RomdirFileStat *SelectModuleFromImages(struct ImageData *images, int nimages, const char *line,
    struct RomdirFileStat *stat);
static void BeginBootupSequence(boot_params *bp);

int start(int argc, char *argv[])
{
	struct ImageData *images;
	struct RomdirFileStat stat;
	boot_params *bp;
	void *buffer;
	char *buf;
	int size, total;

	/* room for one image per argument too, though none is read */
	size = (argc + IMAGE_COUNT) * sizeof(struct ImageData);
	images = __builtin_alloca(size);
	memset(images, 0, size);
	total = sizeof(boot_params) + MAX_MODULES * sizeof(void *);
	if (image + IMAGE_HEADER < image_end) {
		images[PACKED_IMAGE].size = UnpackedSize(image);
		total += ROMDIR_ALIGN(images[PACKED_IMAGE].size);
		images[PACKED_IMAGE].filename = "DATA"; /* NOTE: bug: enables lookup even if ROMDIR is missing */
	}
	if ((buffer = AllocMemory(total)) == NULL)
		SleepThread();
	bp = buffer;
	memset(bp, 0, sizeof(boot_params));
	buffer = (char *)buffer + sizeof(boot_params);
	bp->moddata = buffer;
	buf = (char *)buffer + MAX_MODULES * sizeof(void *);
	bp->ioprp = (void *)(PHYS(buf) & ~(SYSMEM_BLOCK - 1));
	bp->memsize = MEM_SIZE_MB();
	bp->bootmode = RESET_UPDATE_DONE;
	bp->command = NULL;
	if (GetIOPRPStat((void *)BOOT_ROM_START, (void *)BOOT_ROM_SCAN_LIMIT, &images[ROM_IMAGE].stat))
		images[ROM_IMAGE].filename = "ROM";
	if (UnpackImage(image, buf) == images[PACKED_IMAGE].size) {
		if (GetIOPRPStat(buf, buf + IMAGE_SCAN, &images[PACKED_IMAGE].stat))
			buf += ROMDIR_ALIGN(images[PACKED_IMAGE].size);
	}
	bp->ioprp_size = buf - (char *)bp->ioprp + SYSMEM_BLOCK;
	ScanImagesForFile(images, IMAGE_COUNT, &stat, "IOPBTCONF");
	ParseIOPBTCONF(images, IMAGE_COUNT, &stat, bp);
	CpuDisableIntr();
	BeginBootupSequence(bp);
	return 0;
}

/* Allocates nbytes in the first free block after the module large enough for them. */
static void *AllocMemory(int nbytes)
{
	void *addr;
	int size;

	addr = QueryBlockTopAddress(_end);
	addr = BLOCK_ADDR(addr);
	size = QueryBlockSize(addr);
	while (size >= 0 || BLOCK_SIZE(size) < nbytes) {
		size = BLOCK_SIZE(size);
		addr = QueryBlockTopAddress((char *)addr + size);
		addr = BLOCK_ADDR(addr);
		size = QueryBlockSize(addr);
	}
	return AllocSysMemory(ALLOC_ADDRESS, nbytes, addr);
}

/* Looks for a file in the images, the last one first; stops there if no image has it. */
static void ScanImagesForFile(struct ImageData *images, int nimages, struct RomdirFileStat *stat, const char *filename)
{
	int i;

	for (i = nimages - 1; i >= 0; i--) {
		if (images[i].filename && GetFileStatFromImage(&images[i].stat, filename, stat))
			return;
	}
	SleepThread();
}

/*
 * Reads an IOPBTCONF, one line at a time: "@<hex>" the address SYSMEM goes
 * to, "!include <file>" an IOPBTCONF of the images before this one, "#" a
 * comment, and any other line the name of a module to start, taken from the
 * image that has its highest version.
 */
static void ParseIOPBTCONF(struct ImageData *images, int nimages, struct RomdirFileStat *stat, boot_params *bp)
{
	struct RomdirFileStat modstat;
	struct RomdirFileStat incstat;
	char filename[CONF_NAME_SIZE];
	char *p, *end, *q, *d;
	void **list;
	int n;

	n = 0;
	list = &bp->moddata[bp->nmodules];
	p = stat->data;
	end = p + stat->romdirent->size;
	while (p < end) {
		if (*p == '@') {
			p++;
			bp->start = (void *)strtoul(p, &p, 16);
		} else if (*p == '!') {
			if (strncmp(p, INCLUDE_DIRECTIVE, INCLUDE_LENGTH) == 0) {
				d = filename;
				for (q = p + INCLUDE_LENGTH; q < end && *q >= ' ';)
					*d++ = *q++; /* NOTE: bug: no length check on the included file name */
				*d = '\0';
				ScanImagesForFile(images, nimages - 1, &incstat, filename);
				ParseIOPBTCONF(images, nimages, &incstat, bp);
				p = q;
				list = &bp->moddata[bp->nmodules]; /* NOTE: bug: n is not reset */
			}
		} else if (*p != '#') {
			if (SelectModuleFromImages(images, nimages, p, &modstat) == NULL)
				SleepThread();
			list[n] = modstat.data;
			bp->nmodules++;
			n++;
			list[n] = NULL; /* NOTE: bug: the terminator overruns the list at MAX_MODULES */
		}
		while (p < end && *p >= ' ')
			p++;
		while (p < end && *p < ' ')
			p++;
	}
}

/* Looks for the module named at the start of line in the images: the one of the highest version. */
static struct RomdirFileStat *SelectModuleFromImages(struct ImageData *images, int nimages, const char *line,
    struct RomdirFileStat *stat)
{
	struct RomdirFileStat s;
	u_int *field;
	char name[CONF_NAME_SIZE];
	u_short version, best_version;
	int i, best;

	for (i = 0; i < ROM_NAME_LEN && *line > ' '; i++)
		name[i] = *line++;
	name[i] = '\0';
	best = -1;
	best_version = 0;
	for (i = nimages - 1; i >= 0; i--) {
		if (images[i].filename && GetFileStatFromImage(&images[i].stat, name, &s)) {
			version = 0;
			field = GetFileInfo(&s, EXTINFO_VERSION);
			GetFileInfo(&s, EXTINFO_COMMENT);     /* redundant as written */
			if (field)
				version = EXTINFO_VALUE(*field);
			if (best < 0 || best_version < version) {
				best = i;
				best_version = version;
			}
		}
	}
	if (best < 0)
		return NULL;
	return GetFileStatFromImage(&images[best].stat, name, stat);
}

/*
 * Loads SYSMEM where IOPBTCONF placed it and starts it, then loads LOADCORE
 * after it and hands it the boot parameters.
 */
static void BeginBootupSequence(boot_params *bp)
{
	FileInfo_t sysmem, loadcore;
	void **moddata = bp->moddata;
	int memsize = bp->memsize << MB_SHIFT;
	void *addr = bp->start;
	void *top;

	if (ProbeExecutableObject(moddata[0], &sysmem) != EXEC_IRX)
		SleepThread();
	sysmem.text_start = (u_int)addr + MODINFO_SIZE;
	LoadExecutableObject(moddata[0], &sysmem);
	FlushIcache();
	/* SYSMEM returns where the free memory after it starts */
	top = ((void *(*)(int))sysmem.entry)(memsize);
	if (ProbeExecutableObject(moddata[1], &loadcore) != EXEC_IRX)
		SleepThread();
	loadcore.text_start = (u_int)top + MODINFO_SIZE;
	LoadExecutableObject(moddata[1], &loadcore);
	FlushIcache();
	bp->start = (void *)sysmem.text_start;
	((void (*)(boot_params *))loadcore.entry)(bp);
	SleepThread();
}
