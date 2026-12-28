/*
 * The entry point of osdboot, and the way back to the browser when the
 * boot fails.
 */

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <eekernel.h>
#include <sifdev.h>
#include "osd.h"
#include "dbg.h"
#include "util.h"
#include "boot.h"
#include "cnf.h"
#include "module.h"
#include "romosd.h"
#include "fs/fio.h"
#include "gfx/gs.h"
#include "gfx/vbl.h"

#define PDIOC_CLOSEALL  0x5003
#define HDIOC_DEV9OFF   0x4806

#ifdef MAIN_DEBUG
#define DPRINTF(args)   dbg_printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

/* the main thread runs above the loader thread */
#define MAIN_THREAD_PRIO        1
#define LD_THREAD_PRIO          10
#define LD_STACK_SIZE           0x80000

/* characters escaped within a p2lboot.cnf field */
#define CMDLINE_ESCAPED         "\\ "

static unsigned char ld_stack[LD_STACK_SIZE];
static char boot_cmdline[BOOT_LINE_SIZE];
extern char _start[];
extern char kernel_area[];     /* from 4 MB up to the program */

struct boot_param boot_param = { boot_start };

/* The p2lboot.cnf read from memory: the one entry built from the arguments. */
struct mem_entry bootcnf_files[] = {
	{ "p2lboot.cnf", NULL, 0 },
};
struct mem_dir bootcnf_dir = { bootcnf_files, ARRAY_COUNT(bootcnf_files) };

/* Stops the HDD and goes back to the browser, which reports the error. A
   debug build stops instead, with the error in the log. */
void boot_abort(const char *fmt, ...)
{
	static char *const argv[] = { "BootError", "EXEC_HDD_MODULE" };
#if OSDBOOT_DEBUG
	char msg[BOOT_MSG_SIZE];
	va_list ap;
	int n;

	ioplog_show();
	va_start(ap, fmt);
	vsprintf(msg, fmt, ap);
	va_end(ap);
	n = strlen(msg);
	if (n > 0 && msg[n - 1] == '\n') {
		msg[n - 1] = '\0';
	}
	dbg_printf("boot_abort: %.200s\n", msg);
	if (boot_param.ld.msg[0] != '\0') {
		dbg_printf("loader: %.200s\n", boot_param.ld.msg);
	}
	if (boot_param.msg[0] != '\0') {
		dbg_printf("boot: %.200s\n", boot_param.msg);
	}
	dbg_halt();
#endif

	pfs_umount(&boot_param);
	sceDevctl("pfs:", PDIOC_CLOSEALL, NULL, 0, NULL, 0);
	while (sceDevctl("hdd:", HDIOC_DEV9OFF, NULL, 0, NULL, 0) < 0)
		;
	romosd_exec(ARRAY_COUNT(argv), (char **)argv, 1, 1, 1);
}

/* Appends src to the string in buf, with a backslash before each
   character of set. */
void str_escape_cat(int size, char *buf, const char *src, const char *set)
{
	int len;
	char *end;

	len = strlen(buf);
	end = strchr(buf, '\0');
	str_escape(size - len, end, src, '\\', set);
}

int main(int argc, char **argv)
{
	struct boot_param *bp;
	char *kernel, *ramdisk, *module, *root, *console;
	int i;

	dbg_color(DBG_COLOR_MAIN);
	dbg_clrflags(DBG_CONSOLE);
	dbg_clrflags(DBG_FLAG_01);
	DPRINTF(("osdboot: run over the bootcnf!\n"));
	osd_abort = boot_abort;
	bp = &boot_param;
	opt_default(bp);
	kernel = NULL;
	bp->error = BOOT_ERR_NONE;
	bp->no_cdrom = 1;
	bp->display = DISPLAY_NTSC;
	bp->crtmode = NULL;
	ramdisk = NULL;
	module = NULL;
	root = NULL;
	console = NULL;
	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--ntsc") == 0 || strcmp(argv[i], "-n") == 0) {
			bp->display = DISPLAY_NTSC;
		} else if (strcmp(argv[i], "--pal") == 0 || strcmp(argv[i], "-p") == 0) {
			bp->display = DISPLAY_PAL;
		} else if (strcmp(argv[i], "--vga") == 0 || strcmp(argv[i], "-v") == 0) {
			bp->display = DISPLAY_VESA;
		} else if (strcmp(argv[i], "--kernel") == 0 || strcmp(argv[i], "-k") == 0) {
			kernel = argv[++i];
		} else if (strcmp(argv[i], "--ramdisk") == 0 || strcmp(argv[i], "-rd") == 0) {
			ramdisk = argv[++i];
		} else if (strcmp(argv[i], "--module") == 0 || strcmp(argv[i], "-m") == 0) {
			module = argv[++i];
		} else if (strcmp(argv[i], "--root") == 0 || strcmp(argv[i], "-rt") == 0) {
			root = argv[++i];
		} else if (strcmp(argv[i], "--crtmode") == 0) {
			bp->crtmode = argv[++i];
		} else if (strcmp(argv[i], "--console") == 0) {
			console = argv[++i];
		} else {
			break;
		}
	}
	/* The screen follows --crtmode: with "graphics" the kernel takes the mode as already set. */
	if (bp->crtmode != NULL) {
		if (strncasecmp(bp->crtmode, "ntsc", 4) == 0) {
			bp->display = DISPLAY_NTSC;
		} else if (strncasecmp(bp->crtmode, "pal", 3) == 0) {
			bp->display = DISPLAY_PAL;
		} else if (strncasecmp(bp->crtmode, "vesa", 4) == 0) {
			bp->display = DISPLAY_VESA;
		}
	}
	if (kernel == NULL) {
		kernel = "pfs0:/p2lboot/vmlinux";
	}
	if (ramdisk == NULL) {
		ramdisk = "-";
	}
	if (module == NULL) {
		module = "234";
	}
	if (root == NULL) {
		root = "/dev/hda1";
	}

	boot_cmdline[0] = '\0';
	str_escape_cat(sizeof(boot_cmdline), boot_cmdline, "HDD", CMDLINE_ESCAPED);
	str_escape_cat(sizeof(boot_cmdline), boot_cmdline, " ", "\\");
	str_escape_cat(sizeof(boot_cmdline), boot_cmdline, kernel, CMDLINE_ESCAPED);
	str_escape_cat(sizeof(boot_cmdline), boot_cmdline, " ", "\\");
	str_escape_cat(sizeof(boot_cmdline), boot_cmdline, ramdisk, CMDLINE_ESCAPED);
	str_escape_cat(sizeof(boot_cmdline), boot_cmdline, " ", "\\");
	str_escape_cat(sizeof(boot_cmdline), boot_cmdline, module, CMDLINE_ESCAPED);
	str_escape_cat(sizeof(boot_cmdline), boot_cmdline, " ", "\\");
	str_escape_cat(sizeof(boot_cmdline), boot_cmdline, root, CMDLINE_ESCAPED);
	str_escape_cat(sizeof(boot_cmdline), boot_cmdline, " ", "\\");
	/* without "graphics" the kernel shows its messages and the text console on the screen */
#if OSDBOOT_DEBUG
	str_escape_cat(sizeof(boot_cmdline), boot_cmdline, "console=tty0 ", CMDLINE_ESCAPED);
#else
	if (console == NULL) {
		str_escape_cat(sizeof(boot_cmdline), boot_cmdline, "graphics ", CMDLINE_ESCAPED);
	}
#endif
	str_escape_cat(sizeof(boot_cmdline), boot_cmdline, "CONSOLE=", CMDLINE_ESCAPED);
	str_escape_cat(sizeof(boot_cmdline), boot_cmdline, console != NULL ? console : "/dev/null", CMDLINE_ESCAPED);
	/* Extra arguments belong to the same field as the console options. */
	for (; i < argc; i++) {
		str_escape_cat(sizeof(boot_cmdline), boot_cmdline, " ", " ");
		str_escape_cat(sizeof(boot_cmdline), boot_cmdline, argv[i], CMDLINE_ESCAPED);
	}
	bootcnf_files[0].data = boot_cmdline;
	bootcnf_files[0].size = strlen(boot_cmdline);

	DPRINTF(("main: %.400s\n", boot_cmdline));
	module_default(bp);
	dbg_color(DBG_COLOR_IOP);
	module_reboot_iop(bp, MODULE_RESET);
	dbg_color(DBG_COLOR_IOP_UP);
	DPRINTF(("main: IOP reset\n"));
	ioplog_show();
	boot_splash(bp->display);
	vbl_fadeout(0);
	vbl_fadein(gs_rate);
	if (mem_mount(&bootcnf_dir) != 0) {
		(*osd_abort)("memfs_register failed\n");
	}
	boot_read_cnf(bp, FIO_MEM);
	DPRINTF(("main: %d entries\n", bp->nentries));
	if (bp->nentries == 0) {
		(*osd_abort)("invalid entry\n");
	}
	bp->cur = 0;
	InitThread();
	ChangeThreadPriority(GetThreadId(), MAIN_THREAD_PRIO);
	ld_create(&bp->ld, LD_THREAD_PRIO, ld_stack, sizeof(ld_stack), bp->lang, boot_prepare, bp, kernel_area,
	    _start - kernel_area);
	if (bp->menu != NULL) {
		bp->menu(bp);
	}
	DPRINTF(("main: boot\n"));
	ld_boot(&bp->ld, &bp->bootinfo, &bp->reloc);
	(*osd_abort)("can't boot.\n");
	return 0;
}

/* Reads the requested device type (0 for all) and reuses cached entries.
   Memory files are read afresh when requested. Hidden entries go last. */
int boot_read_cnf(struct boot_param *bp, int dev)
{
	int part;
	int i, j, n;
	struct cnf_entry *t, *e;

	cnf_pool_swap();
	if (!bp->no_hdd) {
		if ((dev == 0 || (dev & FIO_DEVMASK) == FIO_HDD) && !(bp->cnf_loaded & LOADED_HDD)) {
			bp->cnf_loaded |= LOADED_HDD;
			for (i = 0; i < HDD_NUNITS; i++) {
				for (part = 1; part < HDD_NPARTS; part++) {
					cnf_load(bp, FIO_HDD_DEV(i, part));
				}
			}
		} else {
			for (i = 0; i < HDD_NUNITS; i++) {
				for (part = 1; part < HDD_NPARTS; part++) {
					cnf_copy(bp, FIO_HDD_DEV(i, part));
				}
			}
		}
	}
	if (!bp->no_mc) {
		if ((dev == 0 || (dev & FIO_DEVMASK) == FIO_MC) && !(bp->cnf_loaded & LOADED_MC)) {
			bp->cnf_loaded |= LOADED_MC;
			cnf_load(bp, FIO_MC);
		} else {
			cnf_copy(bp, FIO_MC);
		}
	}
	if (bp->use_host) {
		if ((dev == 0 || (dev & FIO_DEVMASK) == FIO_HOST) && !(bp->cnf_loaded & LOADED_HOST)) {
			bp->cnf_loaded |= LOADED_HOST;
			cnf_load(bp, FIO_HOST);
		} else {
			cnf_copy(bp, FIO_HOST);
		}
	}
	if (!bp->no_cdrom) {
		if ((dev == 0 || (dev & FIO_DEVMASK) == FIO_CDROM) && !(bp->cnf_loaded & LOADED_CDROM)) {
			bp->cnf_loaded |= LOADED_CDROM;
			cd_init();
			cnf_load(bp, FIO_CDROM);
			cd_stop();
		} else {
			cnf_copy(bp, FIO_CDROM);
		}
	}
	if (dev == 0 || (dev & FIO_DEVMASK) == FIO_MEM) {
		cnf_load(bp, FIO_MEM);
	} else {
		cnf_copy(bp, FIO_MEM);
	}

	cnf_entries(&bp->entries, &bp->nentries);
	n = bp->nentries;
	for (i = 0; i < n / 2; i++) {
		t = bp->entries[i];
		bp->entries[i] = bp->entries[n - 1 - i];
		bp->entries[n - 1 - i] = t;
	}
	bp->nshown = n;
	for (i = 0; i < bp->nshown;) {
		e = bp->entries[i];
		if (e->name[0] == '.') {
			for (j = i; j < bp->nshown - 1; j++) {
				bp->entries[j] = bp->entries[j + 1];
			}
			bp->nshown--;
			bp->entries[bp->nshown] = e;
		} else {
			i++;
		}
	}
	return 0;
}
