/*
 * EESYNC2: tells the EE that the IOP has finished booting, once the loader has
 * started every module of the boot image.
 */

#include <kernel.h>
#include <sif.h>
#include <ioman.h>
#include <sysmem.h>

static char __ps2_libinfo__[16] = "PsIIeesync  ...."; /* unused, but part of the layout */

ModuleInfo Module = { "SyncEE", 0x0201 };

extern struct _iop_library _exp_eesync;

#define SECRMAN_ROM_SIZE        10033   /* the SECRMAN for which the larger block is kept */
#define SECRMAN_SPACE           0x1900
#define SECRMAN_SPACE_DEFAULT   0x100

static int post_boot(void *next, int delayed);
static void reserve_secrman_space(void);

int start(int argc, char *argv[])
{
	bootmode_t *mode;

	mode = QueryBootMode(BOOT_MODE_ILOADP);
	if (mode != NULL) {
		if (mode->data[0] & ILOADP_SIF_INIT) {
			return NO_RESIDENT_END;
		}
		if (mode->data[0] & ILOADP_NO_FILEIO) {
			return NO_RESIDENT_END;
		}
	}
	if (RegisterLibraryEntries(&_exp_eesync) < 0) {
		return NO_RESIDENT_END;
	}
	reserve_secrman_space();
	AddRebootNotifyHandler(post_boot, REBOOT_PRIO_DEFAULT, NULL);
	return RESIDENT_END;
}

static int post_boot(void *next, int delayed)
{
	sceSifSetSMFlag(SIF_STAT_BOOTEND);
	return 0;
}

/*
 * Reserves a block of IOP memory, larger for the 10033-byte rom0:SECRMAN.
 * The file name is decoded just before opening it.
 */
static void reserve_secrman_space(void)
{
	union {
		char c[16];
		u_int w[4];
	} name;
	int fd;
	int size;

	/* Build the twelve bytes of the path, then zero the last word. */
	for (fd = 0; fd < (int)sizeof("rom0:SECRMAN") - 1; fd++) {
		name.c[fd] = 0x70 - (fd + 1) * 4;
	}
	name.w[0] ^= 0x5009071e;
	name.w[1] ^= 0x13110b66;
	name.w[2] ^= 0x0e05051e;
	name.w[3] = 0;
	fd = open(name.c, O_RDONLY);
	if (fd < 0) {
		return;
	}
	size = lseek(fd, 0, SEEK_END);
	if (close(fd) < 0 || size < 0) {
		return;
	}
	if (size == SECRMAN_ROM_SIZE) {
		size = SECRMAN_SPACE;
	} else {
		size = SECRMAN_SPACE_DEFAULT;
	}
	AllocSysMemory(ALLOC_FIRST, size, NULL);
}
