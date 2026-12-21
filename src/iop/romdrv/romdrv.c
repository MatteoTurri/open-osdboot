/*
 * ROMDRV: the device "rom" of ioman, the files of the ROMDIR images: the boot
 * ROM as rom0:, and up to three more images a module adds.
 */

#include <kernel.h>
#include <ioman.h>
#include <sysclib.h>
#include <errno.h>
#include <kerror.h>
#include <romdir.h>

ModuleInfo Module = { "ROM_file_driver", 0x0201 };

static char __ps2_libinfo__[16] = "PsIIromdrv  2340"; /* unused, but part of the layout */

extern struct _iop_library _exp_romdrv;

#define ROM_MAX_IMAGES      4       /* the units of the device */
#define ROM_MAX_FILES       8       /* files open at a time */

/* the boot ROM, unit 0 */
#define BOOT_ROM_SCAN_SIZE  0x40000     /* the part of the boot ROM searched for its ROMDIR */

/* the part of an added image searched for its ROMDIR */
#define ROM_IMAGE_SCAN_SIZE 0x8000

/* an image of the device */
struct rom_image {
	void *start;
	struct romdir_entry *romdir;
	u_char *extinfo;        /* the EXTINFO file, after the ROMDIR */
};

/* an open file */
struct rom_file {
	struct romdir_entry *entry;
	u_char *data;           /* NULL: the slot is free */
	u_char *extinfo;        /* NULL: none */
};

/* the privdata of an open file */
struct rom_handle {
	u_int slot;             /* in rom_files */
	int offset;
};

static int rom_nulldev(void);
static int rom_dev_init(iop_device_t *dev);
static int rom_open(iop_file_t *f, const char *name, int flags, int mode);
static int rom_close(iop_file_t *f);
static int rom_read(iop_file_t *f, void *buf, int size);
static int rom_write(iop_file_t *f, void *buf, int size);
static int rom_lseek(iop_file_t *f, int offset, int whence);

#define NULLDEV     ((void *)rom_nulldev)

static iop_device_ops_t rom_ops = {
	rom_dev_init,
	NULLDEV,                /* deinit */
	NULLDEV,                /* format */
	rom_open,
	rom_close,
	rom_read,
	rom_write,
	rom_lseek,
	NULLDEV,                /* ioctl */
	NULLDEV,                /* remove */
	NULLDEV,                /* mkdir */
	NULLDEV,                /* rmdir */
	NULLDEV,                /* dopen */
	NULLDEV,                /* dclose */
	NULLDEV,                /* dread */
	NULLDEV,                /* getstat */
	NULLDEV,                /* chstat */
};

static iop_device_t rom_dev = { "rom", IOP_DT_FS, 1, "ROM/Flash", &rom_ops };

static struct rom_handle rom_handles[ROM_MAX_FILES];
static struct rom_image rom_images[ROM_MAX_IMAGES];
static struct rom_file rom_files[ROM_MAX_FILES];

int romdrv_init(void);
static struct rom_image *rom_get_image(void *start, void *end, struct rom_image *img);
static struct rom_file *rom_find_file(struct rom_image *img, const char *name, struct rom_file *file);

int start(int argc, char *argv[])
{
	if (RegisterLibraryEntries(&_exp_romdrv) != 0) {
		return NO_RESIDENT_END;
	}
	romdrv_init();
	DelDrv("rom");
	if (AddDrv(&rom_dev) < 0) {
		return NO_RESIDENT_END;
	}
	return RESIDENT_END;
}

static int rom_nulldev(void)
{
	return 0;
}

static int rom_dev_init(iop_device_t *dev)
{
	return 0;
}

int romdrv_init(void)
{
	memset(rom_images, 0, sizeof(rom_images));
	memset(rom_files, 0, sizeof(rom_files));
	memset(rom_handles, 0, sizeof(rom_handles));
	rom_get_image((void *)BOOT_ROM_START, (void *)(BOOT_ROM_START + BOOT_ROM_SCAN_SIZE), &rom_images[0]);
	return 0;
}

/* Mounts an image as romN: with interrupts suspended during the directory scan. */
int romAddDevice(int unit, void *image)
{
	int oldstat;

	if (unit >= ROM_MAX_IMAGES) {  /* NOTE: bug: a negative unit indexes before rom_images */
		return KE_UNIT_USED;
	}
	CpuSuspendIntr(&oldstat);
	if (rom_images[unit].start != NULL) {
		CpuResumeIntr(oldstat);
		return KE_UNIT_USED;
	}
	if (rom_get_image(image, (char *)image + ROM_IMAGE_SCAN_SIZE, &rom_images[unit]) == NULL) {
		CpuResumeIntr(oldstat);
		return KE_NO_ROMDIR;
	}
	CpuResumeIntr(oldstat);
	return KE_OK;
}

/* Removes a unit of the device; its open files stay open. */
int romDelDevice(int unit)
{
	int oldstat;

	if (unit < ROM_MAX_IMAGES) {  /* NOTE: bug: a negative unit indexes before rom_images */
		CpuSuspendIntr(&oldstat);
		if (rom_images[unit].start != NULL) {
			rom_images[unit].start = NULL;
			CpuResumeIntr(oldstat);
			return KE_OK;
		}
		CpuResumeIntr(oldstat);
	}
	return KE_UNIT_NOUSE;
}

static int rom_open(iop_file_t *f, const char *name, int flags, int mode)
{
	int oldstat;
	int i;

	if (f->unit >= ROM_MAX_IMAGES || rom_images[f->unit].start == NULL) { /* NOTE: bug: negative unit unchecked */
		return -ENXIO;
	}
	if (flags != O_RDONLY) {
		return -EACCES;
	}
	CpuSuspendIntr(&oldstat);
	for (i = 0; i < ROM_MAX_FILES; i++) {
		if (rom_files[i].data == NULL) {
			break;
		}
	}
	if (i >= ROM_MAX_FILES) {
		CpuResumeIntr(oldstat);
		return -ENOMEM;
	}
	if (rom_find_file(&rom_images[f->unit], name, &rom_files[i]) == NULL) {
		CpuResumeIntr(oldstat);
		return -ENOENT;
	}
	CpuResumeIntr(oldstat);
	rom_handles[i].slot = i;
	rom_handles[i].offset = 0;
	f->privdata = &rom_handles[i];
	return 0;
}

static int rom_close(iop_file_t *f)
{
	struct rom_handle *handle = f->privdata;

	if (handle->slot >= ROM_MAX_FILES) {
		return -EBADF;
	}
	if (rom_files[handle->slot].data == NULL) {
		return -EBADF;
	}
	rom_files[handle->slot].data = NULL;
	return 0;
}

static int rom_read(iop_file_t *f, void *buf, int size)
{
	struct rom_handle *handle = f->privdata;
	u_int filesize = rom_files[handle->slot].entry->size;
	u_char *data = rom_files[handle->slot].data;

	if (size < 0) {
		return -EINVAL;
	}
	if (filesize < size + handle->offset) {
		size = filesize - handle->offset;
	}
	if (size > 0) {
		memcpy(buf, data + handle->offset, size);
		handle->offset += size;
		return size;
	}
	return 0;
}

static int rom_write(iop_file_t *f, void *buf, int size)
{
	return -EIO;
}

static int rom_lseek(iop_file_t *f, int offset, int whence)
{
	struct rom_handle *handle = f->privdata;
	u_int filesize = rom_files[handle->slot].entry->size;
	u_int base, pos;

	switch (whence) {
	case SEEK_SET:
		base = 0;
		break;
	case SEEK_CUR:
		base = handle->offset;
		break;
	case SEEK_END:
		base = filesize;
		break;
	default:
		return -EINVAL;
	}
	pos = offset + base;  /* NOTE: bug: a position before the start of the file is taken as its end */
	if (filesize < pos) {
		handle->offset = filesize;
	} else {
		handle->offset = pos;
	}
	return handle->offset;
}

/* Scans 16-byte boundaries for the RESET entry at the start of ROMDIR. */
static struct rom_image *rom_get_image(void *start, void *end, struct rom_image *img)
{
	struct romdir_entry *p;
	u_int offset;

	for (p = start, offset = 0; (void *)p < end; p++, offset += sizeof(*p)) {
		if (ROMDIR_IS_RESET(p, offset)) {
			img->start = start;
			img->romdir = p;
			img->extinfo = (u_char *)p + p[1].size; /* the second entry is the ROMDIR, EXTINFO follows it */
			return img;
		}
	}
	img->start = NULL;
	return NULL;
}

/* Stops at a signed byte <= ' ' and compares the first ten bytes. */
static struct rom_file *rom_find_file(struct rom_image *img, const char *name, struct rom_file *file)
{
	u_int fname[ROM_NAME_BUF / sizeof(u_int)];
	struct romdir_entry *p;
	u_int offset;
	u_int extinfo;
	int i;

	offset = 0;
	extinfo = 0;
	p = img->romdir;
	fname[2] = 0;
	fname[1] = 0;
	fname[0] = 0;
	for (i = 0; i < ROM_NAME_BUF; i++) {
		if (*name <= ' ') {
			break;
		}
		((char *)fname)[i] = *name++;
	}
	for (; ((u_int *)p->name)[0] != 0; p++) {
		if (ROMDIR_NAME_EQ(p, fname)) {
			file->entry = p;
			file->data = (u_char *)img->start + offset;
			file->extinfo = NULL;
			if (p->extinfo_size != 0) {
				file->extinfo = img->extinfo + extinfo;
			}
			return file;
		}
		offset += ROMDIR_ALIGN(p->size);
		extinfo += p->extinfo_size;
	}
	return NULL;
}

/* Returns the first EXTINFO record of the requested type, or NULL. */
u_int *rom_get_extinfo(struct rom_file *file, int type)
{
	u_int *p = (u_int *)file->extinfo;
	u_int *end = p + file->entry->extinfo_size / sizeof(u_int);

	for (; p < end; p += 1 + EXTINFO_LEN(*p) / sizeof(u_int)) {
		if (EXTINFO_TYPE(*p) == type) {
			return p;
		}
	}
	return NULL;
}
