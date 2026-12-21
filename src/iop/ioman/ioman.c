/*
 * IOMAN: the file system calls of the IOP. They find the device of a path by
 * its name, "dev[unit]:file", and pass the call to the device's operations;
 * an error sets errno and returns its negative.
 */

#include <kernel.h>
#include <sysmem.h>
#include <sysclib.h>
#include <ctype.h>
#include <stdarg.h>
#include <errno.h>
#include <ioman.h>

#define MAX_DEVICES         16
#define MAX_FILES           32

/* the top bits of a device type: which set of operations the device has */
#define DT_OPS_MASK         0xf0000000

/* the calls that share one routine; those of XOP_EXT need IOP_DT_FSEXT */
#define XOP_CHSTAT          1
#define XOP_GETSTAT         2
#define XOP_MKDIR           4
#define XOP_RMDIR           5
#define XOP_RENAME          7
#define XOP_SYMLINK         8
#define XOP_EXT             0x100
#define XOP_CHDIR           (XOP_EXT | 3)
#define XOP_SYNC            (XOP_EXT | 6)

/* the device of a file slot taken by a call that has not set it yet */
#define IOB_TAKEN           ((iop_device_t *)-20)

/* what parsefile() returns for a path without a known device */
#define BAD_PATH            ((char *)-1)

ModuleInfo Module = { "IO/File_Manager", 0x0202 };

static char __ps2_libinfo__[16] = "PsIIioman   2340"; /* unused, but part of the layout */

extern struct _iop_library _exp_ioman;

/* an entry of the lists of the devices, the ones added and the free ones */
struct dev_entry {
	struct dev_entry *next;             /* first, so that a list head can stand in for an entry */
	iop_device_t *device;
};

int adddeldrv_busy;                     /* AddDrv() or DelDrv() is running */
struct dev_entry *device_free_list;     /* the entries without a device */
int errno;                              /* the error of the last call that failed */
struct dev_entry *device_list;          /* the added devices, the last added first */

iop_file_t _iob[MAX_FILES];             /* the open files, by descriptor */
struct dev_entry device_entries[MAX_DEVICES];

void StdioInit(int mode);
static void open_tty_handles(void);
static int xx_stat(int op, const char *name, struct stat *stat, u_int mask);
static int xx_rename(int op, const char *oldname, const char *newname);
static int xx_dir(int op, const char *name, int mode);
static int _ioabort(const char *str1, const char *str2);
static iop_file_t *new_iob(void);
static iop_file_t *get_iob(int fd);
static iop_device_t *lookup_dev(const char *name, int show_unknown);
static char *parsefile(const char *path, iop_device_t **p_device, int *p_unit);
static void ShowDrv(void);
static void register_tty(void);

int start(int argc, char *argv[])
{
	int i;

	if (RegisterLibraryEntries(&_exp_ioman) != 0) {
		return NO_RESIDENT_END;
	}
	SetRebootTimeLibraryHandlingMode(&_exp_ioman, LIB_REBOOT_EI);
	adddeldrv_busy = 0;
	bzero(device_entries, sizeof(device_entries));
	device_list = NULL;
	device_free_list = device_entries;
	for (i = 0; i < MAX_DEVICES - 1; i++) {
		device_entries[i].next = &device_entries[i + 1];
	}
	bzero(_iob, sizeof(_iob));
	StdioInit(0);
	return RESIDENT_END;
}

/* The library's shutdown entry: with mode 0, stops every device. */
int shutdown(int mode)
{
	struct dev_entry *e;

	if (mode == 0) {
		for (e = device_list; e != NULL; e = e->next) {
			e->device->ops->deinit(e->device);
			e->device = NULL;
		}
	}
	return 0;
}

/* Removes the console device; unless mode is set, adds the one of IOMAN and opens stdin and stdout on it. */
void StdioInit(int mode)
{
	DelDrv("tty");
	if (mode == 0) {
		register_tty();
		open_tty_handles();
	}
}

/* Opens the console as stdin and, once that is stdin, as stdout. */
static void open_tty_handles(void)
{
	close(STDIN);
	close(STDOUT);
	if (open("tty00:", O_RDWR) == STDIN) {
		open("tty00:", O_WRONLY);
	}
}

int open(const char *name, int flags, ...)
{
	iop_file_t *f;
	char *filename;
	iop_device_t *device;
	int unit;
	int mode;
	int r;
	va_list ap;

	va_start(ap, flags);
	mode = va_arg(ap, int); /* NOTE: bug: reads mode even on two-argument calls */
	va_end(ap);
	if ((f = new_iob()) == NULL) {
		errno = EMFILE;
		return -EMFILE;
	}
	if ((filename = parsefile(name, &device, &unit)) == BAD_PATH) {
		errno = ENODEV;
		f->device = NULL;
		return -ENODEV;
	}
	f->mode = flags;
	f->unit = unit;
	f->device = device;
	if ((r = device->ops->open(f, filename, flags, mode)) < 0) {
		errno = -r;
		f->device = NULL;
		return r;
	}
	return f - _iob;
}

static char lseek_err[] = "invalid lseek arg\r\n";

int lseek(int fd, int offset, int whence)
{
	iop_file_t *f;
	int r;

	if ((f = get_iob(fd)) == NULL) {
		errno = EBADF;
		return -EBADF;
	}
	switch (whence) {
	case SEEK_SET:
	case SEEK_CUR:
	case SEEK_END:
		r = f->device->ops->lseek(f, offset, whence);
		if (r < 0) {
			errno = -r;
		}
		break;
	default:
		write(STDOUT, lseek_err, strlen(lseek_err));
		errno = EINVAL;
		return -EINVAL;
	}
	return r;
}

long long lseek64(int fd, long long offset, int whence)
{
	iop_file_t *f;
	iop_device_t *device;
	long long r;

	if ((f = get_iob(fd)) == NULL) {
		errno = EBADF;
		return -EBADF;
	}
	device = f->device;
	if ((device->type & DT_OPS_MASK) != IOP_DT_FSEXT) {
		errno = EUNSUP;
		return -EUNSUP;
	}
	switch (whence) {
	case SEEK_SET:
	case SEEK_CUR:
	case SEEK_END:
		r = device->ops->lseek64(f, offset, whence);
		if (r < 0) {
			errno = -r;
		}
		break;
	default:
		write(STDOUT, lseek_err, strlen(lseek_err));
		errno = EINVAL;
		return -EINVAL;
	}
	return r;
}

int read(int fd, void *buf, int size)
{
	iop_file_t *f;
	int r;

	if ((f = get_iob(fd)) == NULL || !(f->mode & O_RDONLY)) {
		errno = EBADF;
		return -EBADF;
	}
	r = f->device->ops->read(f, buf, size);
	if (r < 0) {
		errno = -r;
	}
	return r;
}

int write(int fd, void *buf, int size)
{
	iop_file_t *f;
	int r;

	if ((f = get_iob(fd)) == NULL || !(f->mode & O_WRONLY)) {
		errno = EBADF;
		return -EBADF;
	}
	r = f->device->ops->write(f, buf, size);
	if (r < 0) {
		errno = -r;
	}
	return r;
}

/* Closes a file or a directory. */
int close(int fd)
{
	iop_file_t *f;
	int r;

	if ((f = get_iob(fd)) == NULL) {
		errno = EBADF;
		return -EBADF;
	}
	if (!(f->mode & O_DIROPEN)) {
		r = f->device->ops->close(f);
	} else {
		r = f->device->ops->dclose(f);
	}
	f->mode = 0;
	f->device = NULL;
	if (r < 0) {
		errno = -r;
		return r;
	}
	return fd;
}

int ioctl(int fd, int cmd, void *param)
{
	iop_file_t *f;
	int r;

	if ((f = get_iob(fd)) == NULL) {
		errno = EBADF;
		return -EBADF;
	}
	r = f->device->ops->ioctl(f, cmd, param);
	if (r < 0) {
		errno = -r;
	}
	return r;
}

int ioctl2(int fd, int cmd, void *arg, u_int arglen, void *buf, u_int buflen)
{
	iop_file_t *f;
	iop_device_t *device;
	int r;

	if ((f = get_iob(fd)) == NULL) {
		errno = EBADF;
		return -EBADF;
	}
	device = f->device;
	if ((device->type & DT_OPS_MASK) != IOP_DT_FSEXT) {
		errno = EUNSUP;
		return -EUNSUP;
	}
	r = device->ops->ioctl2(f, cmd, arg, arglen, buf, buflen);
	if (r < 0) {
		errno = -r;
	}
	return r;
}

int dopen(const char *path)
{
	iop_file_t *f;
	char *filename;
	iop_device_t *device;
	int unit;
	int r;

	if ((f = new_iob()) == NULL) {
		errno = EMFILE;
		return -EMFILE;
	}
	if ((filename = parsefile(path, &device, &unit)) == BAD_PATH) {
		errno = ENODEV;
		f->device = NULL;
		return -ENODEV;
	}
	f->mode = O_DIROPEN;
	f->unit = unit;
	f->device = device;
	if ((r = device->ops->dopen(f, filename)) < 0) {
		errno = -r;
		f->device = NULL;
		return r;
	}
	return f - _iob;
}

int dread(int fd, struct dirent *buf)
{
	iop_file_t *f;
	int r;

	if ((f = get_iob(fd)) == NULL || !(f->mode & O_DIROPEN)) {
		errno = EBADF;
		return -EBADF;
	}
	r = f->device->ops->dread(f, buf);
	if (r < 0) {
		errno = -r;
	}
	return r;
}

int remove(const char *name)
{
	iop_file_t *f;
	char *filename;
	iop_device_t *device;
	int unit;
	int r;

	if ((f = new_iob()) == NULL) {
		errno = EMFILE;
		return -EMFILE;
	}
	if ((filename = parsefile(name, &device, &unit)) == BAD_PATH) {
		errno = ENODEV;
		f->device = NULL;
		return -ENODEV;
	}
	f->unit = unit;
	f->device = device;
	r = device->ops->remove(f, filename);
	f->mode = 0;
	f->device = NULL;
	if (r < 0) {
		errno = -r;
		return r;
	}
	return 0;
}

int mkdir(const char *path, int mode)
{
	return xx_dir(XOP_MKDIR, path, mode);
}

int rmdir(const char *path)
{
	return xx_dir(XOP_RMDIR, path, 0);
}

static int xx_stat(int op, const char *name, struct stat *stat, u_int mask)
{
	iop_file_t *f;
	char *filename;
	iop_device_t *device;
	int unit;
	int r;

	if ((f = new_iob()) == NULL) {
		errno = EMFILE;
		return -EMFILE;
	}
	if ((filename = parsefile(name, &device, &unit)) == BAD_PATH) {
		errno = ENODEV;
		f->device = NULL;
		return -ENODEV;
	}
	f->unit = unit;
	f->device = device;
	if (op == XOP_CHSTAT) {
		r = device->ops->chstat(f, filename, stat, mask);
	} else if (op == XOP_GETSTAT) {
		r = device->ops->getstat(f, filename, stat);
	} else {
		r = ENODEV;                     /* redundant as written */
	}
	f->mode = 0;
	f->device = NULL;
	if (r < 0) {
		errno = -r;
		return r;
	}
	return 0;
}

int getstat(const char *name, struct stat *stat)
{
	return xx_stat(XOP_GETSTAT, name, stat, 0);
}

int chstat(const char *name, struct stat *stat, u_int mask)
{
	return xx_stat(XOP_CHSTAT, name, stat, mask);
}

int format(const char *dev, const char *blockdev, void *arg, int arglen)
{
	iop_file_t *f;
	char *filename;
	iop_device_t *device;
	int unit;
	int r;

	if ((f = new_iob()) == NULL) {
		errno = EMFILE;
		return -EMFILE;
	}
	if ((filename = parsefile(dev, &device, &unit)) == BAD_PATH) {
		errno = ENODEV;
		f->device = NULL;
		return -ENODEV;
	}
	f->unit = unit;
	f->device = device;
	r = device->ops->format(f, filename, blockdev, arg, arglen);
	f->mode = 0;
	f->device = NULL;
	if (r < 0) {
		errno = -r;
		return r;
	}
	return 0;
}

/* Renames or links a file: both names must be on the same device and unit. */
static int xx_rename(int op, const char *oldname, const char *newname)
{
	iop_file_t *f;
	char *filename;
	const char *newfilename;
	iop_device_t *device;
	iop_device_t *newdevice;
	int unit;
	int newunit;
	int r;

	if ((f = new_iob()) == NULL) {
		errno = EMFILE;
		return -EMFILE;
	}
	if ((filename = parsefile(oldname, &device, &unit)) == BAD_PATH) {
		errno = ENODEV;
		f->device = NULL;
		return -ENODEV;
	}
	if (index(newname, ':') != NULL) {
		newfilename = parsefile(newname, &newdevice, &newunit);
		if (newfilename == BAD_PATH || newdevice != device || unit != newunit) {
			errno = EXDEV;
			f->device = NULL;
			return -EXDEV;
		}
	} else {
		newfilename = newname;
	}
	if ((device->type & DT_OPS_MASK) != IOP_DT_FSEXT) {
		errno = EUNSUP;
		f->device = NULL;
		return -EUNSUP;
	}
	f->unit = unit;
	f->device = device;
	if (op == XOP_RENAME) {
		r = device->ops->rename(f, filename, newfilename);
	} else if (op == XOP_SYMLINK) {
		r = device->ops->symlink(f, filename, newfilename);
	} else {
		r = ENODEV;                     /* redundant as written */
	}
	f->mode = 0;
	f->device = NULL;
	if (r < 0) {
		errno = -r;
		return r;
	}
	return 0;
}

int rename(const char *oldname, const char *newname)
{
	return xx_rename(XOP_RENAME, oldname, newname);
}

int symlink(const char *oldname, const char *newname)
{
	return xx_rename(XOP_SYMLINK, oldname, newname);
}

int chdir(const char *name)
{
	return xx_dir(XOP_CHDIR, name, 0);
}

static int xx_dir(int op, const char *name, int mode)
{
	iop_file_t *f;
	char *filename;
	iop_device_t *device;
	int unit;
	int r;

	if ((f = new_iob()) == NULL) {
		errno = EMFILE;
		return -EMFILE;
	}
	if ((filename = parsefile(name, &device, &unit)) == BAD_PATH) {
		errno = ENODEV;
		f->device = NULL;
		return -ENODEV;
	}
	if ((op & XOP_EXT) && (device->type & DT_OPS_MASK) != IOP_DT_FSEXT) {
		errno = EUNSUP;
		f->device = NULL;
		return -EUNSUP;
	}
	f->unit = unit;
	f->device = device;
	if (op == XOP_CHDIR) {
		r = device->ops->chdir(f, filename);
	} else if (op == XOP_MKDIR) {
		r = device->ops->mkdir(f, filename, mode);
	} else if (op == XOP_RMDIR) {
		r = device->ops->rmdir(f, filename);
	} else if (op == XOP_SYNC) {
		r = device->ops->sync(f, filename, mode);
	} else {
		r = ENODEV;                     /* redundant as written */
	}
	f->mode = 0;
	f->device = NULL;
	if (r < 0) {
		errno = -r;
		return r;
	}
	return 0;
}

int sync(const char *dev, int flag)
{
	return xx_dir(XOP_SYNC, dev, flag);
}

int mount(const char *fsname, const char *devname, int flag, void *arg, int arglen)
{
	iop_file_t *f;
	char *filename;
	iop_device_t *device;
	int unit;
	int r;

	if ((f = new_iob()) == NULL) {
		errno = EMFILE;
		return -EMFILE;
	}
	if ((filename = parsefile(fsname, &device, &unit)) == BAD_PATH) {
		errno = ENODEV;
		f->device = NULL;
		return -ENODEV;
	}
	if ((device->type & DT_OPS_MASK) != IOP_DT_FSEXT) {
		errno = EUNSUP;
		f->device = NULL;
		return -EUNSUP;
	}
	f->unit = unit;
	f->device = device;
	r = device->ops->mount(f, filename, devname, flag, arg, arglen);
	f->mode = 0;
	f->device = NULL;
	if (r < 0) {
		errno = -r;
		return r;
	}
	return 0;
}

int umount(const char *fsname)
{
	iop_file_t *f;
	char *filename;
	iop_device_t *device;
	int unit;
	int r;

	if ((f = new_iob()) == NULL) {
		errno = EMFILE;
		return -EMFILE;
	}
	if ((filename = parsefile(fsname, &device, &unit)) == BAD_PATH) {
		errno = ENODEV;
		f->device = NULL;
		return -ENODEV;
	}
	if ((device->type & DT_OPS_MASK) != IOP_DT_FSEXT) {
		errno = EUNSUP;
		f->device = NULL;
		return -EUNSUP;
	}
	f->unit = unit;
	f->device = device;
	r = device->ops->umount(f, filename);
	f->mode = 0;
	f->device = NULL;
	if (r < 0) {
		errno = -r;
		return r;
	}
	return 0;
}

int devctl(const char *name, int cmd, void *arg, u_int arglen, void *buf, u_int buflen)
{
	iop_file_t *f;
	char *filename;
	iop_device_t *device;
	int unit;
	int r;

	if ((f = new_iob()) == NULL) {
		errno = EMFILE;
		return -EMFILE;
	}
	if ((filename = parsefile(name, &device, &unit)) == BAD_PATH) {
		errno = ENODEV;
		f->device = NULL;
		return -ENODEV;
	}
	if ((device->type & DT_OPS_MASK) != IOP_DT_FSEXT) {
		errno = EUNSUP;
		f->device = NULL;
		return -EUNSUP;
	}
	f->unit = unit;
	f->device = device;
	r = device->ops->devctl(f, filename, cmd, arg, arglen, buf, buflen);
	f->mode = 0;
	f->device = NULL;
	if (r < 0) {
		errno = -r;
	}
	return r;
}

int readlink(const char *path, char *buf, u_int buflen)
{
	iop_file_t *f;
	char *filename;
	iop_device_t *device;
	int unit;
	int r;

	if ((f = new_iob()) == NULL) {
		errno = EMFILE;
		return -EMFILE;
	}
	if ((filename = parsefile(path, &device, &unit)) == BAD_PATH) {
		errno = ENODEV;
		f->device = NULL;
		return -ENODEV;
	}
	if ((device->type & DT_OPS_MASK) != IOP_DT_FSEXT) {
		errno = EUNSUP;
		f->device = NULL;
		return -EUNSUP;
	}
	f->unit = unit;
	f->device = device;
	r = device->ops->readlink(f, filename, buf, buflen);
	f->mode = 0;
	f->device = NULL;
	if (r < 0) {
		errno = -r;
	}
	return r;
}

static int _ioabort(const char *str1, const char *str2)
{
	return Kprintf("ioabort exit:%s %s\n", str1, str2);
}

/* Takes a free slot of the file table, marked as taken until the call sets its device. */
static iop_file_t *new_iob(void)
{
	iop_file_t *f;
	int oldstat;

	CpuSuspendIntr(&oldstat);
	for (f = _iob; f < &_iob[MAX_FILES]; f++) {
		if (f->device == NULL) {
			f->device = IOB_TAKEN;
			CpuResumeIntr(oldstat);
			return f;
		}
	}
	CpuResumeIntr(oldstat);
	_ioabort("out of file descriptors", "[too many open]");
	return NULL;
}

static iop_file_t *get_iob(int fd)
{
	if ((u_int)fd >= MAX_FILES) {
		return NULL;
	}
	if (_iob[fd].device == NULL) {
		return NULL;
	}
	return &_iob[fd];
}

static iop_device_t *lookup_dev(const char *name, int show_unknown)
{
	struct dev_entry *e;
	int oldstat;

	CpuSuspendIntr(&oldstat);
	for (e = device_list; e != NULL; e = e->next) {
		if (strcmp(name, e->device->name) == 0) {
			CpuResumeIntr(oldstat);
			return e->device;
		}
	}
	if (show_unknown) {
		Kprintf("Unknown device '%s'\n", name);
		ShowDrv();
	}
	CpuResumeIntr(oldstat);
	return NULL;
}

/*
 * Splits "dev[unit]:file" into its device, its unit (0 if it has none) and
 * the name of the file on the device, which it returns.
 */
static char *parsefile(const char *path, iop_device_t **p_device, int *p_unit)
{
	char devname[32];
	char *colon;
	char *p;
	int n;

	while (*path == ' ') {
		path++;
	}
	if ((colon = index(path, ':')) == NULL) {
		Kprintf("Unknown device '%s'\n", path);
		return BAD_PATH;
	}
	n = colon - path;
	*p_unit = 0;
	strncpy(devname, path, n);  /* NOTE: bug: a device name of 32 characters or more overflows devname */
	p = devname + n;
	*p = '\0';
	if (isdigit(p[-1])) {       /* NOTE: bug: an empty or all-digit name is read before devname */
		while (isdigit(p[-1])) {
			p--;
		}
		*p_unit = strtol(p, NULL, 10);
	}
	*p = '\0';
	if ((*p_device = lookup_dev(devname, 1)) == NULL) {
		return BAD_PATH;
	}
	return colon + 1;
}

static char unsupported_err[] = "io request for unsupported operation\r\n";

/* Reports an operation a device does not have; nothing calls it. */
static int unsupported_operation(void)
{
	write(STDOUT, unsupported_err, strlen(unsupported_err));
	return -1;
}

static int tty_noop(void)
{
	return 0;
}

static char adddeldrv_err[] = "AddDrv()/DelDrv() recursive/mutithread call error !!";

static int showdrvflag = 1;

int AddDrv(iop_device_t *device)
{
	struct dev_entry *e;
	int oldstat;

	CpuSuspendIntr(&oldstat);
	if (adddeldrv_busy) {
		Kprintf(adddeldrv_err);
		CpuResumeIntr(oldstat);
		return -1;
	}
	if (lookup_dev(device->name, 0) != NULL || device_free_list == NULL) {
		CpuResumeIntr(oldstat);
		return -1;
	}
	adddeldrv_busy = 1;
	CpuResumeIntr(oldstat);
	e = device_free_list;
	e->device = device;
	device_free_list = e->next;
	if (device->ops->init(device) >= 0) {
		e->next = device_list;
		device_list = e;
		showdrvflag = 1;
		adddeldrv_busy = 0;
		return 0;
	}
	e->device = NULL;
	e->next = device_free_list;
	device_free_list = e;
	adddeldrv_busy = 0;
	return -1;
}

int DelDrv(const char *name)
{
	struct dev_entry *e;
	struct dev_entry *prev;
	int oldstat;

	CpuSuspendIntr(&oldstat);
	if (adddeldrv_busy) {
		Kprintf(adddeldrv_err);
		CpuResumeIntr(oldstat);
		return -1;
	}
	adddeldrv_busy = 1;
	CpuResumeIntr(oldstat);
	/* the head of the list stands in for the entry before the first */
	prev = (struct dev_entry *)&device_list;
	for (e = device_list; e != NULL; e = e->next) {
		if (strcmp(name, e->device->name) == 0) {
			break;
		}
		prev = e;
	}
	if (e != NULL && e->device->ops->deinit(e->device) >= 0) {
		e->device = NULL;
		prev->next = e->next;
		e->next = device_free_list;
		device_free_list = e;
		adddeldrv_busy = 0;
		return 0;
	}
	adddeldrv_busy = 0;
	return -1;
}

int GetDevType(int fd)
{
	iop_file_t *f;

	if ((f = get_iob(fd)) == NULL) {
		errno = EBADF;
		return -EBADF;
	}
	return f->device->type;
}

/* Prints the known devices, the first time after a device is added. */
static void ShowDrv(void)
{
	struct dev_entry *e;

	if (showdrvflag) {
		Kprintf("Known devices are ");
		for (e = device_list; e != NULL; e = e->next) {
			Kprintf(" %s:(%s) ", e->device->name, e->device->desc);
		}
		Kprintf("\n");
	}
	showdrvflag = 0;
}

/*
 * The console until a module adds its own: the operations of a device without
 * IOP_DT_FSEXT do nothing, the others are NULL.
 */
/* clang-format off */
static iop_device_ops_t dev_tty_ops = {
	(void *)tty_noop, (void *)tty_noop, (void *)tty_noop, (void *)tty_noop,
	(void *)tty_noop, (void *)tty_noop, (void *)tty_noop, (void *)tty_noop,
	(void *)tty_noop, (void *)tty_noop, (void *)tty_noop, (void *)tty_noop,
	(void *)tty_noop, (void *)tty_noop, (void *)tty_noop, (void *)tty_noop,
	(void *)tty_noop,
};
/* clang-format on */

static iop_device_t dev_tty = { "tty", IOP_DT_CHAR, 1, "CONSOLE", &dev_tty_ops };

static void register_tty(void)
{
	AddDrv(&dev_tty);
}
