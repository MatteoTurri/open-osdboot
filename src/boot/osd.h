#ifndef OSD_H
#define OSD_H

/*
 * The types shared by the parts of osdboot: the entries of p2lboot.cnf,
 * the boot information of the kernel and the boot parameters.
 */

#include "reloc.h"
#include "loader.h"

#define BOOT_LINE_SIZE  0x400

/* cnf_entry.opt: the words after the files */
#define CNF_OPT_IMAGESET        0
#define CNF_OPT_ROOT            1       /* the root device */
#define CNF_OPT_ARGS            2       /* the kernel options */
#define CNF_NOPTS               3

/* One line of p2lboot.cnf. */
struct cnf_entry {
	const char *name;
	int dev;            /* the device the file was read from */
	int unused_08;      /* unused, but part of the layout */
	int kernel_dev;
	const char *kernel;
	int ramdisk_dev;    /* 0: none */
	const char *ramdisk;
	const char *opt[CNF_NOPTS];     /* CNF_OPT_* */
	const char *rest;   /* remaining text after escape processing */
};

/* The console settings handed to the kernel. */
struct ps2_sysconf {
	short timezone;
	char aspect;
	char datenotation;
	char language;
	char spdif;
	char summertime;
	char timenotation;
	char video;         /* 0: RGB, 1: component */
};

struct ps2_rtc {
	unsigned char padding_1;
	unsigned char sec;
	unsigned char min;
	unsigned char hour;
	unsigned char padding_2;
	unsigned char day;
	unsigned char mon;
	unsigned char year;
};

/* What the kernel finds at its start: struct ps2_bootinfo of PS2 Linux. */
struct ps2_bootinfo {
	unsigned int pccard_type;
	char *opt_string;
	unsigned int reserved0;     /* osdboot: the IOP's SIF command address */
	unsigned int reserved1;
	struct ps2_rtc boot_time;
	unsigned int mach_type;
	unsigned int pcic_type;
	struct ps2_sysconf sysconf;
	unsigned int magic;
	int size;
	unsigned int sbios_base;
	unsigned int maxmem;
	unsigned int stringsize;
	char *stringdata;
	char *ver_vm;
	char *ver_rb;
	char *ver_model;
	char *ver_ps1drv_rom;
	char *ver_ps1drv_hdd;
	char *ver_ps1drv_path;
	char *ver_dvd_id;
	char *ver_dvd_rom;
	char *ver_dvd_hdd;
	char *ver_dvd_path;
};

/* the severity of the errors met while booting; a worse one replaces the
   message of a lighter one */
#define BOOT_ERR_NONE   0
#define BOOT_ERR_WARN   (-1)
#define BOOT_ERR_FAIL   (-2)
#define BOOT_ERR_FATAL  (-3)

/* boot_param.cnf_loaded: device types already checked for p2lboot.cnf, even if opening it failed */
#define LOADED_HOST     0x01
#define LOADED_HDD      0x04
#define LOADED_MC       0x08
#define LOADED_CDROM    0x20

/* The boot parameters: the user options, the messages for the menu and
   what the kernel is started with. */
struct boot_param {
	void (*menu)(struct boot_param *bp);
	char unused_04[0x18];       /* unused, but part of the layout */
	int cur;                    /* the selected entry */
	struct cnf_entry **entries;
	int nshown;                 /* the entries before the hidden ones */
	int nentries;
	int timeout;                /* the "timeout" option */
	int display;                /* DISPLAY_* */
	char sig[0x4c];             /* of the entry chosen last, from SIG_PATH */
	int cnf_loaded;             /* LOADED_* */
	int error;                  /* the worst BOOT_ERR_* so far; msg tells it */
	char msg[BOOT_MSG_SIZE];    /* message for the worst error */
	int iop_ready;              /* the IOP runs the modules of an image */
	int unused_48C;             /* unused, but part of the layout */
	int unused_490;             /* unused, but part of the layout */
	int pfs_mounted;            /* the system partition is on pfs0: */
	struct loader ld;
	struct ps2_bootinfo bootinfo;
	char unused_1148[0x434];    /* unused, but part of the layout */
	struct reloc_info reloc;    /* the EE image */
	int image_dev;              /* where the image files are read from */
	int unused_1594;            /* unused, but part of the layout */
	const char *iop_image;      /* formats of the image file names, */
	const char *ee_image;       /* given the name of the image set */
	int unused_15A0;            /* unused, but part of the layout */
	int unused_15A4;            /* unused, but part of the layout */
	void (*iop_hook)(struct boot_param *bp);
	void (*boot_hook)(struct boot_param *bp);
	int (*cd_hook)(struct boot_param *bp, int on);
	int unused_15B4;            /* unused, but part of the layout */
	int unused_15B8;            /* unused, but part of the layout */
	int use_host;               /* read host: too */
	int lang;                   /* MSG_* */
	int unused_15C4;            /* unused, but part of the layout */
	int unused_15C8;            /* unused, but part of the layout */
	int no_mc;                  /* devices not to read */
	int no_hdd;
	int no_cdrom;
	int unused_15D8;            /* unused, but part of the layout */
	int unused_15DC;            /* unused, but part of the layout */
	int unused_15E0;            /* unused, but part of the layout */
	int no_rootcheck;
	int mount_pfs;              /* mount pfs0: to read the versions */
	const char *crtmode;        /* the screen mode of the kernel, NULL: the one of display */
};

#endif /* OSD_H */
