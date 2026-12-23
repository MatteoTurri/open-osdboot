/*
 * The CXD9611, the SSBUS buffer of the expansion bay: the presence check,
 * power sequence and interrupt of the device in the bay.
 */

#include <kernel.h>
#include <stdio.h>
#include <speedregs.h>
#include "dev9priv.h"

#define EXPBAY_POWER_DELAY  500000

void expbay_set_stat(int stat)
{
	DEV9_REG(DEV9_R_1464) = stat & EXPBAY_STAT_MASK;
}

int expbay_device_probe(void)
{
	if (DEV9_REG(DEV9_R_1462) & CARD_CD_LOW_BIT) {
		return -1;
	}
	return 0;
}

int expbay_device_reset(void)
{
	if (dev9_device_probe()) {
		return -1;
	}
	DEV9_REG(DEV9_R_POWER) = 0;
	DEV9_REG(DEV9_R_POWER) |= EXPBAY_POWER_START;
	DelayThread(EXPBAY_POWER_DELAY);
	DEV9_REG(DEV9_R_1460) |= PCIC_1460_SPD;
	DEV9_REG(DEV9_R_POWER) |= DEV9_POWER_BIT0;
	DelayThread(EXPBAY_POWER_DELAY);
	return 0;
}

void expbay_card_stop(void)
{
	DEV9_REG(DEV9_R_1466) = DEV9_INTR_MASKED;
	DEV9_REG(DEV9_R_1460) = DEV9_REG(DEV9_R_1464) = DEV9_REG(DEV9_R_POWER) = 0;
}

static int expbay_intr(void *unused)
{
	if (p_dev9_intr_cb) {
		p_dev9_intr_cb(DEV9_INTR_DEVICE);
	}
	DEV9_REG(DEV9_R_1466) = DEV9_INTR_MASKED;
	DEV9_REG(DEV9_R_1466) = DEV9_INTR_ENABLED;
	return 1;
}

int expbay_init(void)
{
	SSBUS_REG(SSBUS_COM_DELAY) = SSBUS_COMMON_DELAY;
	SSBUS_REG(SSBUS_DEV3_DELAY) = DEV3_PROBE_DELAY;
	SSBUS_REG(SSBUS_DEV9_DELAY) = DEV9_PROBE_DELAY;
	DPRINTF(("dev9: bay power %04x, status %04x\n", DEV9_REG(DEV9_R_POWER), DEV9_REG(DEV9_R_1462)));
	if (DEV9_REG(DEV9_R_POWER) == 0) {
		DEV9_REG(DEV9_R_1466) = DEV9_INTR_MASKED;
		DEV9_REG(DEV9_R_1460) = DEV9_REG(DEV9_R_1464) = DEV9_REG(DEV9_R_POWER) = 0;
		if (speed_device_init() != 0) {
			return NO_RESIDENT_END;
		}
	}
	DPRINTF(("dev9: SPEED %04x %04x %04x, reg 20 %04x\n", SPD_REG16(SPD_R_REV_1), SPD_REG16(SPD_R_REV_3),
	    SPD_REG16(SPD_R_REV_8), SPD_REG16(SPD_R_20)));
	if (dev9_init() != 0) {
		return NO_RESIDENT_END;
	}
	CpuDisableIntr();
	RegisterIntrHandler(INUM_PCMCIA, HTYPE_C, expbay_intr, NULL);
	EnableIntr(INUM_PCMCIA);
	CpuEnableIntr();
	DEV9_REG(DEV9_R_1466) = DEV9_INTR_ENABLED;
	if (RegisterLibraryEntries(&_exp_dev9) != 0) {
		return NO_RESIDENT_END;
	}
	printf("dev9: CXD9611(ssbus buffer) driver start\n");
	return RESIDENT_END;
}
