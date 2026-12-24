/*
 * The module images: the IOP is rebooted with the image set chosen by the
 * selected entry, and the EE side of the set is located for the loader.
 */

#include <stdio.h>
#include <string.h>
#include <sifrpc.h>
#include <sifdev.h>
#include <libcdvd.h>
#include "osd.h"
#include "dbg.h"
#include "util.h"
#include "cpu.h"
#include "module.h"
#include "reboot.h"
#include "fs/fio.h"
#include "ui/msg.h"
#include "auth/encpack.h"

#ifdef MODULE_DEBUG
#define DPRINTF(args)   dbg_printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

/* An image set built into osdboot. */
struct module_image {
	int selectable;     /* can be named by an entry */
	const char *name;
	void *iop;
	void *iop_end;
	void *ee;           /* NULL: read from a file */
	void *ee_end;
};

#define CDROM_PREFIX_LEN    (sizeof("cdrom0:\\") - 1)

/* The image files linked in. */
extern unsigned char modrt[], modrt_end[], modlinux[], modlinux_end[];
extern unsigned char mod234_ee[], mod234_ee_end[];

struct module_image module_images[] = {
	{ 0, "rt", modrt, modrt_end, NULL, NULL },
	{ 1, "234", modlinux, modlinux_end, mod234_ee, mod234_ee_end },
};

/* Uses the runtime image for reset, otherwise the set named by the selected entry. */
int module_find(struct boot_param *bp, int type, struct module_image **mp)
{
	int i;

	if (type == MODULE_RESET) {
		*mp = &module_images[0];
	} else {
		if (bp->cur < 0 || bp->cur >= bp->nentries) {
			if (bp->error >= BOOT_ERR_WARN) {
				bp->error = BOOT_ERR_FAIL;
				msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_NO_ENTRY_SPECIFIED);
			}
			return -1;
		}
		for (i = 0; i < ARRAY_COUNT(module_images); i++) {
			if (module_images[i].selectable
			    && strcmp(bp->entries[bp->cur]->opt[CNF_OPT_IMAGESET], module_images[i].name) == 0) {
				break;
			}
		}
		if (i < ARRAY_COUNT(module_images)) {
			*mp = &module_images[i];
		} else {
			if (bp->error >= BOOT_ERR_WARN) {
				bp->error = BOOT_ERR_FAIL;
				msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_NO_VERSION,
				    bp->entries[bp->cur]->opt[CNF_OPT_IMAGESET]);
			}
			return -1;
		}
	}
	return 0;
}

void module_default(struct boot_param *bp)
{
	bp->image_dev = 0;
	bp->ee_image = bp->iop_image = "[embedded] mod%s";
}

/* Calls the hook before reboot and again once the file services are ready. */
int module_reboot_iop(struct boot_param *bp, int type)
{
	char name[BOOT_PATH_SIZE];
	struct module_image *m;

	/* the log of the IOP drivers goes with them */
	if (type == MODULE_RESET) {
		ioplog_clear();
	} else {
		ioplog_show();
	}
	DPRINTF(("module_reboot_iop %d\n", type));
	if (module_find(bp, type, &m) < 0) {
		return -1;
	}
	sprintf(name, bp->iop_image, m->name);
	if ((bp->image_dev & FIO_DEVMASK) == FIO_CDROM) {
		strupr(name + CDROM_PREFIX_LEN);
	}
	if (bp->iop_ready) {
		sceCdInit(SCECdEXIT);
	}
	bp->iop_ready = 0;
	if (bp->iop_hook != NULL) {
		bp->iop_hook(bp);
	}
	bp->unused_48C = 0;
	bp->unused_490 = 0;
	sceSifInitRpc(0);
	DPRINTF(("module_reboot_iop: rebooting with %s\n", name));
	iop_reboot(m->iop, (char *)m->iop_end - (char *)m->iop, 0, 0);
	sceSifExitRpc();
	while (sceSifSyncIop() != 1)
		;
	sceSifInitRpc(0);
	sceFsReset();
	sceFsInit();
	if (type != MODULE_RESET) {
		sceCdInit(SCECdEXIT);
		ohci_reset();
	}
	bp->iop_ready = 1;
	if (bp->iop_hook != NULL) {
		bp->iop_hook(bp);
	}
	return 0;
}

#define OHCI_BASE       0xbf801600
#define OHCI_REG(off)   (*(volatile int *)(OHCI_BASE + (off)))
#define OHCI_CONTROL    0x04
#define OHCI_CMDSTATUS  0x08
#define OHCI_INTRDISABLE 0x14
#define OHCI_HCR        1   /* host controller reset */
#define OHCI_RESET_SPINS 999999

/* a halfword past the OHCI registers: meaning not known */
#define USB_REG_80      (*(volatile short *)(OHCI_BASE + 0x80))

/* the IOP's DMA control of channels 7 to 13, and the enable bit of the
   channel of the USB */
#define IOP_DPCR2       (*(volatile int *)0xbf801570)
#define DPCR2_USB_ENABLE 0x08000000

/* Resets the USB host controller and enables its DMA channel. */
void ohci_reset(void)
{
	int status;
	int i;

	status = cpu_get_status();
	cpu_set_status(status & ~SR_KERNEL_DI);
	OHCI_REG(OHCI_INTRDISABLE) = -1;
	OHCI_REG(OHCI_CMDSTATUS) = OHCI_HCR;
	OHCI_REG(OHCI_CONTROL) = 0;
	i = 0;
	while (OHCI_REG(OHCI_CMDSTATUS) & OHCI_HCR) {
		if (++i > OHCI_RESET_SPINS) {
			dbg_printf("ohci: reset failed, status=%x\n", OHCI_REG(OHCI_CMDSTATUS));
			break;
		}
	}
	IOP_DPCR2 |= DPCR2_USB_ENABLE;
	USB_REG_80 = 1;
	cpu_set_status(status);
}

/* the bytes at the start of an EE image file that hold its headers */
#define EE_HEADER_MAX   0x1000

/* Locates the EE side of an image set, reading and decrypting it from a
   file when it is not built in. */
int module_load_ee(struct boot_param *bp)
{
	char name[BOOT_PATH_SIZE];
	struct module_image *m;
	FIO *fp;
	struct encpack *pack;
	char *buf;
	int size;

	pack = NULL;
	fp = NULL;
	if (module_find(bp, MODULE_ENTRY, &m) < 0) {
		return -1;
	}
	sprintf(name, bp->ee_image, m->name);
	if ((bp->image_dev & FIO_DEVMASK) == FIO_CDROM) {
		strupr(name + CDROM_PREFIX_LEN);
	}
	if (m->ee != NULL) {
		if (reloc_init(&bp->reloc, m->ee, (char *)m->ee_end - (char *)m->ee) == 0) {
			return 0;
		}
	} else {
		fp = fio_fopen(name, "r");
		if (fp == NULL) {
			goto fail;
		}
		size = fio_size(fp);
		if (size < 0) {
			goto fail;
		}
		buf = (char *)(((int)bp->ld.heap + EE_QUADWORD_SIZE - 1) & ~(EE_QUADWORD_SIZE - 1));
		DPRINTF(("module_load_ee: %s, %d bytes at %08x\n", name, size, buf));
		if (bp->ld.heap_end < buf + size) {
			goto fail;
		}
		bp->ld.heap = buf + size;
		if (size != fio_readall(fp, buf, size)) {
			goto fail;
		}
		fio_close(fp);
		fp = NULL;
		DPRINTF(("module_load_ee: %s read\n", name));
		pack = encpack_create(name, buf, EE_HEADER_MAX, NULL);
		if (pack == NULL || pack->error != 0) {
			goto fail;
		}
		if (encpack_decrypt(pack, buf, size) != 0) {
			goto fail;
		}
		if (reloc_init(&bp->reloc, buf + pack->packoffset, pack->packsize) != 0) {
			goto fail;
		}
		encpack_destroy(pack);
		return 0;
	}
fail:
	if (fp != NULL) {
		fio_close(fp);
	}
	if (pack != NULL) {
		encpack_destroy(pack);
	}
	if (bp->error >= BOOT_ERR_WARN) {
		bp->error = BOOT_ERR_FAIL;
		msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_SBIOS);
	}
	return -1;
}
