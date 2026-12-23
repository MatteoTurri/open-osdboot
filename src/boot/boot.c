/*
 * Kernel loading, root partition checks and preparation of the boot
 * information passed to Linux.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <eekernel.h>
#include <sifdev.h>
#include <sifcmd.h>
#include <libscf.h>
#include <libcdvd.h>
#include "osd.h"
#include "dbg.h"
#include "util.h"
#include "boot.h"
#include "cpu.h"
#include "module.h"
#include "romosd.h"
#include "auth/auth.h"
#include <auth_image.h>
#include "dev/dev9.h"
#include "fs/fio.h"
#include "gfx/font.h"
#include "gfx/gs.h"
#include "ui/msg.h"
#include "ui/ui.h"

#ifdef BOOT_DEBUG
#define DPRINTF(args)   dbg_printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

#define RAM_OPT         "ram="
#define DRIVER_PATH_SIZE 0x110

#define BOOTINFO_MAGIC  0x50324c42      /* "P2LB" */

struct font *boot_font = NULL;
char boot_romver[16] = "";         /* rom0:ROMVER, read once */

/* boot screen dimensions in cells */
#define BOOT_COLS       58
#define BOOT_ROWS       20

static struct cell boot_cells[BOOT_COLS * BOOT_ROWS];
static struct ui boot_ui;

/* Checks the selected entry before requesting a kernel load. */
void boot_start(struct boot_param *bp)
{
	char kernel[BOOT_PATH_SIZE];
	char initrd[BOOT_PATH_SIZE];
	struct cnf_entry *e;
	int err;

	err = 0;
	if (bp->cur < 0 || bp->cur >= bp->nentries) {
		return;
	}
	e = bp->entries[bp->cur];
	DPRINTF(("boot_start: entry %d, %s\n", bp->cur, e->name));
	fio_makepath(kernel, sizeof(kernel), e->kernel, e->kernel_dev);
	if (e->ramdisk_dev != 0) {
		fio_makepath(initrd, sizeof(initrd), e->ramdisk, e->ramdisk_dev);
	} else {
		strcpy(initrd, "");
	}
	if ((e->kernel_dev & FIO_DEVMASK) == FIO_CDROM || (e->ramdisk_dev & FIO_DEVMASK) == FIO_CDROM) {
		cd_init();
		if (bp->cd_hook == NULL || bp->cd_hook(bp, 1) != 0) {
			if (bp->error >= BOOT_ERR_WARN) {
				bp->error = BOOT_ERR_FAIL;
				strcpy(bp->msg, msg_find(bp->lang, TXT_CANCELED, ""));
			}
			err = 1;
		}
	}
	if (!err && !bp->no_rootcheck && boot_check_root(e->opt[CNF_OPT_ROOT]) != 0) {
		if (bp->error >= BOOT_ERR_WARN) {
			bp->error = BOOT_ERR_FAIL;
			strcpy(bp->msg, msg_find(bp->lang, TXT_NO_ROOT, ""));
		}
		err = 1;
	}
	if ((e->kernel_dev & FIO_DEVMASK) == FIO_PFS || (e->ramdisk_dev & FIO_DEVMASK) == FIO_PFS) {
		pfs_mount(bp);
	}
	if (!err) {
		ld_start(&bp->ld, kernel, initrd);
	}
}

#define ROOT_PREFIX     "/dev/hd"
#define ROOT_MAXLEN     10      /* "/dev/hdXNN" */

/* Checks HDD partitions only. Other root devices pass unchecked. */
int boot_check_root(const char *root)
{
	char path[16];
	int dev;
	char *p;

	if (strncmp(root, ROOT_PREFIX, sizeof(ROOT_PREFIX) - 1) != 0) {
		return 0;
	}
	if (strlen(root) > ROOT_MAXLEN) {
#if OSDBOOT_DEBUG
		DPRINTF(("boot_check_root: %s too long\n", root));
#endif
		return -1;
	}
	strcpy(path, root);
	p = strstr(path, "hd");
	strcat(p, ":");
	fio_parsedev(p, NULL, &dev, 0);
#if OSDBOOT_DEBUG
	DPRINTF(("boot_check_root: %s, device %x\n", root, dev));
#endif
	if (dev == 0) {
		return -1;
	}
	return hdd_findpart(dev) != -1 ? 0 : -1;
}

/* Displays the boot screen with a single "@". */
void boot_splash(int display)
{
	char s[] = "@";
	div_t x, y;
	int px, py;
	int col, row;
	int c;
	struct font *font;

	/* the place of the "@" on each display, in pixels */
	switch (display) {
	case DISPLAY_NTSC:
		px = 150;
		py = 230;
		break;
	case DISPLAY_VESA:
		px = 150;
		py = 230;
		break;
	case DISPLAY_PAL:
		px = 150;
		py = 230;
		break;
	default:
		return;
	}
	font = boot_font;
	if (font == NULL) {
		boot_font = font = font_builtin();
		if (font == NULL) {
			return;
		}
	}
	c = s[0];
	if (font->lookup != NULL) {
		c = font->lookup(font->map, c); /* redundant as written */
	}
	x = div(px, boot_font->w);
	y = div(py, boot_font->h);
	col = x.quot;
	row = y.quot;
	if (ui_init(&boot_ui, boot_cells, display, boot_font, BOOT_COLS, BOOT_ROWS, x.rem, y.rem, UI_WHITE, UI_BLACK)
	    != 0) {
		return;
	}
	ui_input_init(&boot_ui);
	scr_printf_at(&boot_ui.scr, col, row, ATTR(UI_WHITE, UI_BLACK), s);
	ui_getkey(&boot_ui, ui_nowait);
#if OSDBOOT_DEBUG
	dbg_attach(&boot_ui.scr);
#endif
}

/* Appends s to the strings built at p, up to end. */
#define PUT_STR(s)              \
    do {                        \
        n = strlen(s);          \
        if (p + n > end)        \
            goto full;          \
        strcpy(p, s); /* NOTE: bug: the NUL falls past the buffer if p + n == end */ \
        p += n;                 \
    } while (0)

/* Ends the string built at p. */
#define PUT_END()               \
    do {                        \
        if (p + 1 > end)        \
            goto full;          \
        *p++ = '\0';            \
    } while (0)

/* Appends a version string, "na" if it could not be read (ret < 0), and
   points field at it. */
#define PUT_VER(field, buf)             \
    {                                   \
        s = ret < 0 ? "na" : (buf);     \
        bi->field = p;                  \
        PUT_STR(s);                     \
        PUT_END();                      \
    }

/* Builds the kernel boot information and restarts the IOP with the selected
   modules. Returns nonzero to abort the boot. */
int boot_prepare(void *arg, char *msg, int size)
{
	struct ps2_rtc rtc;
	sceCdCLOCK clock;
	char model[32];
	char mvid[ROMOSD_ID_SIZE];
	char romid[ROMOSD_ID_SIZE];
	char ps1drv_rom[ROMOSD_VER_SIZE];
	char ps1drv_hdd[ROMOSD_VER_SIZE];
	char ps1drv_path[DRIVER_PATH_SIZE];
	char dvd_id[16];
	char dvd_rom[ROMOSD_VER_SIZE];
	char dvd_hdd[ROMOSD_VER_SIZE];
	char dvd_path[DRIVER_PATH_SIZE];
	char *endp;
	struct boot_param *bp = arg;
	struct ps2_bootinfo *bi = &bp->bootinfo;
	struct cnf_entry *e;
	char *base, *end, *p;
	const char *s, *mode;
	int n, ret, mounted, type;
	unsigned int subaddr;

	DPRINTF(("boot_prepare\n"));
	sprintf(msg, "This is last state of boot sequence!");
	e = bp->entries[bp->cur];
	/* fixed boot time, 2001-01-01 00:00:00 (BCD) */
	clock = (sceCdCLOCK){ 0, 0, 0, 0, 0, 1, 1, 1 };
	*(sceCdCLOCK *)&rtc = clock;
	if (module_load_ee(bp) != 0) {
		return 1;
	}
	memset(bi, 0, sizeof(*bi));
	sysconf_get(&bi->sysconf);
	bi->size = sizeof(*bi);
	bi->magic = BOOTINFO_MAGIC;
	base = bp->ld.heap;
	end = bp->ld.heap_end;
	p = base + AUTH_IMAGE_SIZE;
	if (p > end) {
		goto full;
	}
	bi->stringdata = p;
	bi->opt_string = p;
	PUT_STR("root=");
	if (strncmp(e->opt[CNF_OPT_ROOT], "//", 2) == 0) {
		PUT_STR(e->opt[CNF_OPT_ROOT] + 1);
	} else {
		PUT_STR(e->opt[CNF_OPT_ROOT]);
	}
	switch (bp->display) {
	case DISPLAY_PAL:
		mode = "pal";
		break;
	case DISPLAY_VESA:
		mode = "vesa0,60";
		break;
	case DISPLAY_NTSC:
	default:
		mode = "ntsc";
		break;
	}
	PUT_STR(" crtmode=");
	PUT_STR(mode);
	PUT_STR(" ");
	PUT_STR(e->opt[CNF_OPT_ARGS]);
	PUT_STR(""); /* redundant as written */
	PUT_END();

	if (bp->mount_pfs) {
		pfs_mount(bp);
	}
	mounted = bp->pfs_mounted;
	romosd_init();
	pfs_umount(bp);

	ret = romosd_get_model(model);
	PUT_VER(ver_model, model);
	ret = romosd_get_mvid(mvid);
	PUT_VER(ver_vm, mvid);
	ret = romosd_get_romid(romid);
	PUT_VER(ver_rb, romid);
	ret = romosd_get_ps1drv_ver(ps1drv_rom, ROMOSD_ROM);
	PUT_VER(ver_ps1drv_rom, ps1drv_rom);
	ret = mounted ? romosd_get_ps1drv_ver(ps1drv_hdd, ROMOSD_HDD) : -1;
	PUT_VER(ver_ps1drv_hdd, ps1drv_hdd);
	ret = mounted ? romosd_get_ps1drv_path(ps1drv_path) : -1;
	PUT_VER(ver_ps1drv_path, ps1drv_path);
	ret = romosd_get_dvdplayer_region();
	if (ret < 0) {
		s = "na";
	} else {
		s = dvd_id;
		sprintf(dvd_id, "%c", ret);
	}
	bi->ver_dvd_id = p;
	PUT_STR(s);
	PUT_END();
	ret = romosd_get_dvdplayer_ver(dvd_rom, ROMOSD_ROM);
	PUT_VER(ver_dvd_rom, dvd_rom);
	ret = mounted ? romosd_get_dvdplayer_ver(dvd_hdd, ROMOSD_HDD) : -1;
	PUT_VER(ver_dvd_hdd, dvd_hdd);
	ret = mounted ? romosd_get_dvdplayer_path(dvd_path) : -1;
	PUT_VER(ver_dvd_path, dvd_path);
	if (p >= end) {
full:
		msg_format(msg, size, bp->lang, TXT_OPTIONS_LONG);
		return 1;
	}
	bi->stringsize = p - bi->stringdata;
	bp->ld.heap = p;

	if (auth_image_build(base, AUTH_IMAGE_SIZE, AUTH_IMAGE_SIZE) < 0) {
		if (bp->error >= BOOT_ERR_FAIL) {
			bp->error = BOOT_ERR_FATAL;
			strcpy(bp->msg, "hoge error");
		}
		return 1;
	}
#if OSDBOOT_DEBUG
	ioplog_show();  /* the IOP drivers are replaced next */
#endif
	if (module_reboot_iop(bp, MODULE_ENTRY) != 0) {
		goto reset;
	}
	/* where the IOP takes SIF commands, for the SBIOS */
	subaddr = sceSifGetReg(SIF_SYSREG_SUBADDR);
	if (auth_image_install(base, AUTH_IMAGE_SIZE) < 0) {
		if (bp->error >= BOOT_ERR_FAIL) {
			bp->error = BOOT_ERR_FATAL;
			strcpy(bp->msg, "hunya error");
		}
		goto reset;
	}
	type = dev9_type();
	ret = dev9_probe(type);
	if (ret < 0) {
		if (bp->error >= BOOT_ERR_FAIL) {
			bp->error = BOOT_ERR_FATAL;
			msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_CANNOT_START);
		}
reset:
#if OSDBOOT_DEBUG
		ioplog_clear();
#endif
		module_reboot_iop(bp, MODULE_RESET);
		return 1;
	}
	bi->pcic_type = type;
	bi->pccard_type = ret;
	bi->maxmem = GetMemorySize();

	/* "ram=<size>[KkMm]" among the kernel options */
	for (s = e->opt[CNF_OPT_ARGS]; *s != '\0'; s++) {
		if (strncmp(s, RAM_OPT, sizeof(RAM_OPT) - 1) == 0 && (s == e->opt[CNF_OPT_ARGS] || s[-1] == ' ')) {
			s += sizeof(RAM_OPT) - 1;
			n = strtol(s, &endp, 0);
			if (s != endp) {
				switch (*endp) {
				case 'M':
				case 'm':
					n <<= 20;
					break;
				case 'K':
				case 'k':
					n <<= 10;
					break;
				}
				bi->maxmem = n;
			}
		}
	}
	bi->reserved0 = subaddr;
	bi->mach_type = romver_is_tool();
	bi->boot_time.sec = rtc.sec;
	bi->boot_time.min = rtc.min;
	bi->boot_time.hour = rtc.hour;
	bi->boot_time.day = rtc.day;
	bi->boot_time.mon = rtc.mon;
	bi->boot_time.year = rtc.year;
	if (bp->boot_hook != NULL) {
		bp->boot_hook(bp);
	}
#if OSDBOOT_DEBUG
	DPRINTF(("boot_prepare: the kernel starts after the log\n"));
	dbg_pages(DBG_BOOT_PAGE_SECS);
#endif
	return 0;
}

/* Mounts the system partition of the HDD on pfs0:. */
int pfs_mount(struct boot_param *bp)
{
	int ret;

	if (bp->pfs_mounted) {
		return 0;
	}
	if (sceMount("pfs0:", "hdd0:__system", SCE_MT_RDONLY, NULL, 0) != 0) {
		ret = -1;
	} else {
		bp->pfs_mounted = 1;
		ret = 0;
	}
	return ret;
}

int pfs_umount(struct boot_param *bp)
{
	if (bp->pfs_mounted) {
		sceUmount("pfs0:");
	}
	bp->pfs_mounted = 0;
	return 0;
}

/* Unused stub. */
int func_01001948(void)
{
	return 0;
}

/* Returns the ROM version, "0160EC20010704" for instance: read once from
   rom0:ROMVER. */
char *romver_read(void)
{
	int fd;

	if (boot_romver[0] == '\0') {
		fd = sceOpen("rom0:ROMVER", SCE_RDONLY);
		if (fd == -1) {
			dbg_printf("Can't open rom0:ROMVER\n");
		}
		if (sceRead(fd, boot_romver, ROMVER_LEN) == -1) {
			dbg_printf("Can't read rom error\n");
		}
		sceClose(fd);
	}
	return boot_romver;
}

/* A development tool has a 'T' for its region. */
int romver_is_tool(void)
{
	return romver_read()[ROMVER_REGION] == 'T';
}

void sysconf_get(struct ps2_sysconf *sc)
{
	sceOsdConfigParam config;

	memset(sc, 0, sizeof(*sc));
	sc->timezone = sceScfGetTimeZone();
	sc->aspect = sceScfGetAspect();
	sc->datenotation = sceScfGetDateNotation();
	sc->language = sceScfGetLanguage();
	sc->spdif = sceScfGetSpdif();
	sc->summertime = sceScfGetSummerTime();
	sc->timenotation = sceScfGetTimeNotation();
	sc->video = 0;
	if (!romver_is_tool()) {
		GetOsdConfigParam(&config);
		sc->video = config.videoOutput;
	}
}
