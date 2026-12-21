/*
 * The driver of the DEV9 expansion device: finds which controller the console
 * has, the PCMCIA slot or the expansion bay, starts it, and passes each
 * request on to the code of that controller.
 */

#include <kernel.h>
#include <ioman.h>
#include <stdio.h>
#include "dev9priv.h"

/* devctl requests of dev9x */
#define DDIOC_MODEL         0x4401  /* the controller, DEV9_TYPE_* */
#define DDIOC_OFF           0x4402  /* powers the device off */

#define DEV9_CARD_STOP_DELAY    1000000

static char __ps2_libinfo__[16] = "PsIIDEV9    2349"; /* unused, but part of the layout */

ModuleInfo Module = { "dev9", 0x0201 };

int dev9type = DEV9_TYPE_PCMCIA;
dev9_intr_cb_t p_dev9_intr_cb = NULL;

static int dev9x_dummy(void);
static int dev9x_devctl(iop_file_t *f, const char *name, int cmd, void *args, u_int arglen, void *buf, u_int buflen);

/* clang-format off */
static iop_device_ops_t dev9x_ops = {
	(void *)dev9x_dummy, (void *)dev9x_dummy, (void *)dev9x_dummy, (void *)dev9x_dummy,
	(void *)dev9x_dummy, (void *)dev9x_dummy, (void *)dev9x_dummy, (void *)dev9x_dummy,
	(void *)dev9x_dummy, (void *)dev9x_dummy, (void *)dev9x_dummy, (void *)dev9x_dummy,
	(void *)dev9x_dummy, (void *)dev9x_dummy, (void *)dev9x_dummy, (void *)dev9x_dummy,
	(void *)dev9x_dummy, (void *)dev9x_dummy, (void *)dev9x_dummy, (void *)dev9x_dummy,
	(void *)dev9x_dummy, (void *)dev9x_dummy, (void *)dev9x_dummy, dev9x_devctl,
};
/* clang-format on */

static iop_device_t dev9x_dev = { "dev9x", IOP_DT_FS | IOP_DT_FSEXT, 1, "DEV9", &dev9x_ops };

void dev9_set_1460(int val)
{
	if (dev9type == DEV9_TYPE_PCMCIA) {
		pcic_set_1460(val);
	}
}

void dev9_set_stat(int stat)
{
	switch (dev9type) {
	case DEV9_TYPE_PCMCIA:
		pcmcia_set_stat(stat);
		break;
	case DEV9_TYPE_EXPBAY:
		expbay_set_stat(stat);
		break;
	}
}

/* voltage is in volts, 3 or 5, unlike PCIC_VCC_* */
int dev9_ssbus_mode(int voltage)
{
	switch (dev9type) {
	case DEV9_TYPE_PCMCIA:
		return pcic_ssbus_mode(voltage);
	case DEV9_TYPE_EXPBAY:
		return 0;
	}
	return -1;
}

int dev9_device_probe(void)
{
	switch (dev9type) {
	case DEV9_TYPE_PCMCIA:
		return pcmcia_device_probe();
	case DEV9_TYPE_EXPBAY:
		return expbay_device_probe();
	}
	return -1;
}

int dev9_device_reset(void)
{
	switch (dev9type) {
	case DEV9_TYPE_PCMCIA:
		return pcmcia_device_reset();
	case DEV9_TYPE_EXPBAY:
		return expbay_device_reset();
	}
	return -1;
}

void Dev9CardStop(void)
{
	switch (dev9type) {
	case DEV9_TYPE_PCMCIA:
		pcmcia_card_stop();
		break;
	case DEV9_TYPE_EXPBAY:
		expbay_card_stop();
		break;
	}
	DelayThread(DEV9_CARD_STOP_DELAY);
}

int dev9_card_find_manfid(u_int manfid)
{
	switch (dev9type) {
	case DEV9_TYPE_PCMCIA:
		return pcmcia_card_find_manfid(manfid);
	case DEV9_TYPE_EXPBAY:
		return 0;
	}
	return -1;
}

void dev9_set_intr_cb(dev9_intr_cb_t cb)
{
	p_dev9_intr_cb = cb;
}

static int dev9x_devctl(iop_file_t *f, const char *name, int cmd, void *args, u_int arglen, void *buf, u_int buflen)
{
	switch (cmd) {
	case DDIOC_MODEL:
		return dev9type;
	case DDIOC_OFF:
		Dev9CardStop();
		return 0;
	}
	return 0;
}

static int dev9x_dummy(void)
{
	return 0;
}

int shutdown(void)
{
	return 0;
}

int start(void)
{
	int res;

	switch (DEV9_REG(DEV9_R_REV) & DEV9_REV_TYPE_MASK) {
	case DEV9_REV_CXD9566:
		dev9type = DEV9_TYPE_PCMCIA;
		printf("dev9: CXD9566 detected.\n");
		res = pcmcia_init();
		break;
	case DEV9_REV_CXD9611:
		dev9type = DEV9_TYPE_EXPBAY;
		printf("dev9: CXD9611 detected.\n");
		res = expbay_init();
		break;
	default:
		printf("dev9: unknown dev9 hardware.\n");
		res = NO_RESIDENT_END;
		break;
	}
	if (res == RESIDENT_END) {
		DelDrv("dev9x");
		if (AddDrv(&dev9x_dev) != 0) {
			res = NO_RESIDENT_END;
		}
	}
	return res;
}
