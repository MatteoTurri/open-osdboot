/*
 * Power-up of the DEV9 expansion device (the HDD & Ethernet unit, in the
 * PCMCIA slot or the expansion bay) and its SPEED chip, done from the EE.
 */

#include <stdio.h>
#include <string.h>
#include "dev9.h"
#include "boot/cpu.h"
#include "boot/dbg.h"
#include "boot/util.h"

#ifdef DEV9_DEBUG
#define DPRINTF(args)   dbg_printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

#define DEV9_BASE           0xbf800000
#define DEV9_REG8(off)      (*(volatile unsigned char *)(DEV9_BASE + (off)))
#define DEV9_REG16(off)     (*(volatile unsigned short *)(DEV9_BASE + (off)))
#define DEV9_REG32(off)     (*(volatile unsigned int *)(DEV9_BASE + (off)))
#define SPD_REG8(off)       (*(volatile unsigned char *)(SPD_BASE + (off)))
#define SPD_REG16(off)      (*(volatile unsigned short *)(SPD_BASE + (off)))

/* The AIF forwards the card interrupt on a development machine. */
#define AIF_REGBASE         0xb8000000
#define AIF_REG16(off)      (*(volatile unsigned short *)(AIF_REGBASE + (off)))
#define AIF_IDENT           0x00
#define AIF_INTSR           0x04
#define AIF_INTEN           0x06
#define AIF_IDENT_VALUE     0xa1
#define AIF_INTR_PCMCIA     0x04

#define DEV9_R_1460         0x1460
#define DEV9_R_1462         0x1462
#define DEV9_R_1464         0x1464
#define DEV9_R_1466         0x1466
#define DEV9_R_1468         0x1468
#define DEV9_R_146A         0x146a
#define DEV9_R_POWER        0x146c
#define DEV9_R_REV          0x146e
#define DEV9_R_1474         0x1474
#define DEV9_R_1476         0x1476
#define DEV9_R_147A         0x147a
#define DEV9_R_147C         0x147c
#define DEV9_R_147E         0x147e

/* SSBUS configuration of the DEV9 area */
#define SSBUS_DEV9_ADDR     0x1410
#define SSBUS_DEV3_DELAY    0x1418
#define SSBUS_DEV9_DELAY    0x141c
#define SSBUS_COM_DELAY     0x1420

#define SSBUS_COMMON_DELAY  0x51011
#define SSBUS_ADDR_MASK     0x1fffffff
#define DEV3_PROBE_DELAY    0xe01a3043
#define DEV3_CARD_DELAY     0x801a0066
#define DEV3_CARD_DELAY_FAST 0x801a1066
#define DEV9_PROBE_DELAY    0xef1a3043

/* DEV9_R_REV: the high nibble identifies the controller. */
#define DEV9_MIN_REV        0x12
#define DEV9_NTYPES         4

/* DEV9_R_1460: card window */
#define PCIC_WINDOW_ATTR      2       /* attribute memory */
#define PCIC_WINDOW_SPD       5       /* SPEED registers */

/* the card status, DEV9_R_1462 */
#define CARD_STAT_CD        (CARD_CD_LOW_BIT | CARD_CD_HIGH_BIT)
#define CARD_STAT_VS1       0x0004  /* voltage sense pins */
#define CARD_STAT_VS2       0x0008
#define CARD_STAT_READY     0x0080
#define CARD_STAT_POWER_OK  0x0100
#define CARD_STAT_VOLTAGE   (CARD_STAT_POWER_OK | CARD_STAT_VS1 | CARD_STAT_VS2)

/* The loader treats either single bit as partial insertion. */
#define CARD_CD_INSERTED    0x0000
#define CARD_CD_LOW_BIT     0x0001
#define CARD_CD_HIGH_BIT    0x0002
#define CARD_CD_ABSENT      CARD_STAT_CD

/* DEV9_R_POWER */
#define DEV9_POWER_VCC_3V   0x04
#define DEV9_POWER_VCC_5V   0x08
#define EXPBAY_POWER_START  0x04
#define EXPBAY_POWER_ON     0x05

#define SPD_IF_INIT         0x78
#define SPD_IF_UDMA         0x01
#define SPD_INTR_ATA0       0x01
#define SPD_TIMING_PIO4     0x23
#define SPD_TIMING_MWDMA2   0x24
#define SPD_TIMING_UDMA4    0x61

#define DEV9_POWER_DELAY    1000000
#define DEV9_CIS_DELAY      20000000    /* from ready to the read of the CIS */
#define CIS_RETRY_BASE      1000000
#define DEV9_MAX_RETRIES    5       /* of the Ethernet self test */
#define DEV9_RETRY_STEPS    1000    /* delay calls per failed test */
#define DEV9_RETRY_DELAY    1000
#define DEV9_CIS_TRIES      8
#define DEV9_CIS_MIN_TUPLES 5       /* known tuples that make a CIS look good */

/* CIS tuple codes */
#define CISTPL_DEVICE       0x01
#define CISTPL_NO_LINK      0x14
#define CISTPL_VERS_1       0x15
#define CISTPL_DEVICE_OC    0x1c
#define CISTPL_MANFID       0x20
#define CISTPL_FUNCID       0x21
#define CISTPL_END          0xff

#define DEV9_CIS_SIZE       0x1000
#define CIS_DUMP_LINES      16
#define CIS_BYTES_PER_LINE  16

/* A line of the dump of the card's CIS, and the CIS, one byte of each
   attribute memory word. */
static char dev9_line[0x400];
static unsigned char dev9_cis[DEV9_CIS_SIZE];

/* CP0 Status of the caller, and the same in kernel mode with interrupts
   off, in which the device registers are reached. */
static unsigned int dev9_status;
static unsigned int dev9_kstatus;

/* Set by dev9_init for an adapter not made by Sony in the expansion bay. */
static int dev9_third_party;

/* The start of the CIS of the HDD & Ethernet unit. */
/* clang-format off */
unsigned char dev9_cis_hdd[0x80] = {
	CISTPL_DEVICE,    0x03, 0xd9, 0x01, 0xff,
	CISTPL_DEVICE_OC, 0x04, 0x02, 0xd9, 0x01, 0xff,
	CISTPL_MANFID,    0x04, 0xf1, 0x00, 0x00, 0x53, /* 0x00f1, 0x5300 */
	CISTPL_FUNCID,    0x02, 0xfe, 0x01,
	CISTPL_VERS_1,    0x5c, 0x07, 0x00,             /* 7.0 */
	'(', 'C', ')', '2', '0', '0', '0', ' ', 'S', 'o', 'n', 'y',
	' ', 'C', 'o', 'm', 'p', 'u', 't', 'e', 'r', ' ', 'E', 'n',
	't', 'e', 'r', 't', 'a', 'i', 'n', 'm', 'e', 'n', 't', ' ',
	'I', 'n', 'c', '.', ' ', 'A', 'l', 'l', ' ', 'r', 'i', 'g',
	'h', 't', 's', ' ', 'r', 'e', 's', 'e', 'r', 'v', 'e', 'd',
	'.', '\0',
	'H', 'D', 'D', ' ', '&', ' ', 'E', 't', 'h', 'e', 'r', 'n',
	'e', 't', ' ', 'I', '/', 'F', ' ', 'f', 'o', 'r', ' ', 'P',
	'S', '2', '\0',
	0xff,                                       /* end of the strings */
	CISTPL_NO_LINK,   0x00,
	CISTPL_END,
};
/* clang-format on */

static void dev9_init(int type, int powered);

static void dev9_delay(unsigned int n)
{
	volatile unsigned int i = 0;

	while (i++ < n) {
	}
}

static unsigned short dev9_card_stat(void)
{
	return DEV9_REG16(DEV9_R_1462);
}

/* Powers the card at 5 V or 3.3 V. */
static void dev9_card_power(int vcc_5v, int type)
{
	unsigned short val;

	if (type == DEV9_TYPE_PCMCIA1) {
		vcc_5v = !vcc_5v;       /* its two voltage bits are swapped */
	}
	val = vcc_5v ? DEV9_POWER_VCC_5V : DEV9_POWER_VCC_3V;
	val |= 0xd2;
	DEV9_REG16(DEV9_R_POWER) = val;
	val |= 1;
	dev9_delay(DEV9_POWER_DELAY);
	DEV9_REG16(DEV9_R_POWER) = val;
	dev9_delay(DEV9_POWER_DELAY);
}

static void dev9_power_off(void)
{
	DEV9_REG16(DEV9_R_POWER) = 0;
}

static void dev9_set_1460(int val)
{
	DEV9_REG16(DEV9_R_1460) = val;
}

/* Returns the device type from the revision of the DEV9 controller:
   DEV9_TYPE_*, 0 if unknown. */
int dev9_type(void)
{
	int rev, type;

	dev9_status = cpu_get_status();
	dev9_kstatus = dev9_status & ~SR_KERNEL_DI;
	cpu_set_status(dev9_kstatus);
	DEV9_REG32(SSBUS_COM_DELAY) = SSBUS_COMMON_DELAY;
	DEV9_REG32(SSBUS_DEV3_DELAY) = DEV3_PROBE_DELAY;
	DEV9_REG32(SSBUS_DEV9_DELAY) = DEV9_PROBE_DELAY;
	DEV9_REG32(SSBUS_DEV9_ADDR) = SPD_BASE & SSBUS_ADDR_MASK;
	rev = DEV9_REG8(DEV9_R_REV);
	type = rev >> 4;
	cpu_set_status(dev9_status);
	if (rev < DEV9_MIN_REV || type >= DEV9_NTYPES) {
		return 0;
	}
	return type;
}

/* Returns a DEV9_CARD_* code or -1 after repeated Ethernet failures.
   Only the PCMCIA slot needs a card information structure (CIS). The
   Ethernet test is skipped on an adapter not made by Sony: it always fails
   there, and the kernel leaves the network of such an adapter off. */
int dev9_probe(int type)
{
	int found, powered, result, retry;
	int bad, tries, known, vcc_5v, ntuples, k, i, j;
	unsigned short stat;
	volatile unsigned short *attr;
	unsigned char *cis;
	char *p;
	int fast;       /* selects the other delay of the DEV3 bus; left at 0 */
	unsigned int intmask;   /* extra interrupt mask bits for the caller */
	int c, len;
	unsigned int val;

	fast = 0;
	intmask = 0;
	retry = 0;
again:
	result = DEV9_CARD_NONE;
	bad = 0;
	found = 0;
	powered = 0;
	dev9_status = cpu_get_status();
	dev9_kstatus = dev9_status & ~SR_KERNEL_DI;
	cpu_set_status(dev9_kstatus);
	/* a card already powered */
	if (type == DEV9_TYPE_PCMCIA && (DEV9_REG16(DEV9_R_1474) & 1)) {
		cpu_set_status(dev9_status);
		DPRINTF(("dev9_probe: card already powered\n"));
		cpu_set_status(dev9_kstatus);
		found = 1;
		powered = 1;
		tries = 0;
	} else if (type == DEV9_TYPE_EXPBAY) {
		DEV9_REG16(DEV9_R_1466) = 1;
		if (DEV9_REG16(DEV9_R_1462) & 1) {
			goto done;
		}
		if ((DEV9_REG16(DEV9_R_POWER) & EXPBAY_POWER_ON) == EXPBAY_POWER_ON && (DEV9_REG16(DEV9_R_1460) & 1)) {
			cpu_set_status(dev9_status);
			DPRINTF(("dev9_probe: device already powered\n"));
			cpu_set_status(dev9_kstatus);
		} else {
			cpu_set_status(dev9_status);
			DPRINTF(("dev9_probe: powering the device on\n"));
			cpu_set_status(dev9_kstatus);
			DEV9_REG16(DEV9_R_POWER) = 0;
			DEV9_REG16(DEV9_R_POWER) = EXPBAY_POWER_START;
			cpu_set_status(dev9_status);
			dev9_delay(DEV9_POWER_DELAY);
			cpu_set_status(dev9_kstatus);
			DEV9_REG16(DEV9_R_1460) = 1;
			DEV9_REG16(DEV9_R_POWER) = EXPBAY_POWER_ON;
			cpu_set_status(dev9_status);
			dev9_delay(DEV9_POWER_DELAY);
			cpu_set_status(dev9_kstatus);
		}
		dev9_init(type, 0);
		result = DEV9_CARD_HDD_ETHER;
		cpu_set_status(dev9_status);
		if (dev9_third_party || smap_test() == 0) {
			goto done;
		}
		retry++;
		cpu_set_status(dev9_kstatus);
		DEV9_REG16(DEV9_R_POWER) = 0;
		cpu_set_status(dev9_status);
		if (retry >= DEV9_MAX_RETRIES) {
			return -1;
		}
		for (j = 0; j < retry * DEV9_RETRY_STEPS; j++) {
			delay(DEV9_RETRY_DELAY);
		}
		goto again;
	} else {
		if (type == DEV9_TYPE_PCMCIA1) {
			DEV9_REG16(DEV9_R_1476) = 1;
			DEV9_REG16(DEV9_R_147A) = 0;
			DEV9_REG16(DEV9_R_147C) = 1;
			DEV9_REG16(DEV9_R_1468) = 0xffff;
			DEV9_REG16(DEV9_R_147E) = 0;
		} else {
			DEV9_REG16(DEV9_R_1468) = 0xff7f;
			DEV9_REG16(DEV9_R_147E) = 1;
		}
		DEV9_REG16(DEV9_R_146A) = 0xffff;
		DEV9_REG16(DEV9_R_1464) = 0xffff;
		DEV9_REG16(DEV9_R_1466) = 0xffff;
		if (AIF_REG16(AIF_IDENT) == AIF_IDENT_VALUE) {
			AIF_REG16(AIF_INTSR) = 0xff;
			if (type == DEV9_TYPE_PCMCIA1) {
				AIF_REG16(AIF_INTEN) = 0;
			} else {
				dev9_status |= intmask; /* redundant as written */
				AIF_REG16(AIF_INTEN) = AIF_INTR_PCMCIA;
			}
		}
		stat = dev9_card_stat();
		cpu_set_status(dev9_status);
		switch (stat & CARD_STAT_CD) {
		case CARD_CD_INSERTED:
			break;
		case CARD_CD_LOW_BIT:
		case CARD_CD_HIGH_BIT:
			DPRINTF(("dev9_probe: card not fully inserted\n"));
			return DEV9_CARD_NONE;
		case CARD_CD_ABSENT:
		default:
			DPRINTF(("dev9_probe: no card\n"));
			return DEV9_CARD_NONE;
		}
		switch (stat & CARD_STAT_VOLTAGE) {
		case CARD_STAT_VOLTAGE:
			vcc_5v = 1;
			break;
		case CARD_STAT_POWER_OK:
		case CARD_STAT_POWER_OK | CARD_STAT_VS2:
			vcc_5v = 0;
			break;
		default:
			return DEV9_CARD_NONE;
		}
		result = DEV9_CARD_UNKNOWN;
		cpu_set_status(dev9_kstatus);
		dev9_card_power(vcc_5v, type);
		tries = 0;
		/* read the CIS until it looks good, waiting twice as long each time */
read_cis:
		while (!(dev9_card_stat() & CARD_STAT_READY)) {
		}
		cpu_set_status(dev9_status);
		dev9_delay(DEV9_CIS_DELAY);
		cpu_set_status(dev9_kstatus);
		dev9_set_1460(PCIC_WINDOW_ATTR);
		cis = dev9_cis;
		attr = (volatile unsigned short *)SPD_BASE;
		for (i = 0; i < DEV9_CIS_SIZE; i++) {
			*cis++ = *attr++;
		}
		ntuples = 0;
		cpu_set_status(dev9_status);
		if (dev9_cis[0] <= CISTPL_DEVICE || dev9_cis[0] == CISTPL_END) {
			/* Count recognized tuples, including the end marker. */
			j = 0;
			do {
				known = 0;
				switch (dev9_cis[j]) {
				case CISTPL_DEVICE:
				case CISTPL_VERS_1:
				case CISTPL_MANFID:
				case CISTPL_FUNCID:
					known = 1;
					break;
				case CISTPL_END:
					j = DEV9_CIS_SIZE;
					known = 1;
					break;
				}
				j += dev9_cis[j + 1] + 2; /* NOTE: bug: reads past the buffer on CISTPL_END */
				ntuples += known;
			} while (j < DEV9_CIS_SIZE);
		}
		if (memcmp(dev9_cis, dev9_cis_hdd, sizeof(dev9_cis_hdd)) == 0 && type == DEV9_TYPE_PCMCIA) {
			found = 1;
		} else {
			bad = 1;
		}
		cpu_set_status(dev9_kstatus);
		if (!bad || ntuples >= DEV9_CIS_MIN_TUPLES) {
			goto cis_done;
		}
		tries++;
		cpu_set_status(dev9_status);
		cpu_set_status(dev9_kstatus);
		if (tries >= DEV9_CIS_TRIES) {
			goto cis_done;
		}
		for (i = CIS_RETRY_BASE, j = 0; j < tries + 2; j++) {
			i <<= 1;
		}
		dev9_delay(i);
		goto read_cis;
	}
cis_done:
	val = DEV3_CARD_DELAY;
	if (fast) { /* redundant as written */
		val = DEV3_CARD_DELAY_FAST;
	}
	DEV9_REG32(SSBUS_DEV3_DELAY) = val;
	/* A failed comparison requests a dump even if a retry succeeded. */
	if (tries >= DEV9_CIS_TRIES /* redundant as written */ || bad) {
		cpu_set_status(dev9_status);
		DPRINTF(("dev9_probe: bad CIS\n"));
		for (i = 0; i < CIS_DUMP_LINES; i++) {
			j = i * CIS_BYTES_PER_LINE;
			p = dev9_line;
			p += sprintf(p, "%02x: ", j);
			for (k = 0; k < CIS_BYTES_PER_LINE; k++) {
				p += sprintf(p, "%02x ", dev9_cis[j + k]);
			}
			for (k = 0; k < CIS_BYTES_PER_LINE; k++) {
				c = dev9_cis[j + k];
				if (c < 0x20 || c >= 0x7f) {
					len = sprintf(p, ".");
				} else {
					len = sprintf(p, "%c", c);
				}
				p += len;
			}
			sprintf(p, "\n");
			DPRINTF(("%s", dev9_line));
		}
		cpu_set_status(dev9_kstatus);
	}
	if (!found) {
		goto done;
	}
	dev9_init(type, powered);
	result = DEV9_CARD_HDD_ETHER;
	cpu_set_status(dev9_status);
	if (smap_test() == 0) {
		goto done;
	}
	retry++;
	cpu_set_status(dev9_kstatus);
	dev9_power_off();
	DEV9_REG16(DEV9_R_1474) = 0;
	cpu_set_status(dev9_status);
	if (retry >= DEV9_MAX_RETRIES) {
		return -1;
	}
	for (j = 0; j < retry * DEV9_RETRY_STEPS; j++) {
		delay(DEV9_RETRY_DELAY);
	}
	goto again;
done:
	cpu_set_status(dev9_status);
	return result;
}

static void dev9_init(int type, int powered)
{
	int rev;
	int reg20 = 0;
#ifdef DEV9_DEBUG
	int reg20_after = 0;
#endif

	cpu_set_status(dev9_status);
	DPRINTF(("dev9_init: type %d, powered %d\n", type, powered));
	cpu_set_status(dev9_kstatus);
	DEV9_REG32(SSBUS_DEV3_DELAY) = DEV3_PROBE_DELAY;
	DEV9_REG32(SSBUS_DEV9_DELAY) = DEV9_PROBE_DELAY;
	if (type == DEV9_TYPE_PCMCIA) {
		if (powered == 0) {
			dev9_set_1460(PCIC_WINDOW_ATTR);
			DEV9_REG16(DEV9_R_1476) = 0;
			DEV9_REG16(DEV9_R_1474) = 0;
			DEV9_REG16(DEV9_R_1474) = 5;
			dev9_set_1460(PCIC_WINDOW_SPD);
			SPD_REG8(SPD_R_20) = 1;
			DEV9_REG16(DEV9_R_1474) = 7;
			DEV9_REG16(DEV9_R_1476) = 0x43;
		} else {
			dev9_set_1460(PCIC_WINDOW_SPD);
		}
		dev9_delay(DEV9_POWER_DELAY);
		DEV9_REG16(DEV9_R_POWER) &= ~1;
	}
	if (type == DEV9_TYPE_EXPBAY) {
		/* Sony's SPEED reads register 0x20 as 1; an adapter not made by
		   Sony does not drive the upper byte, so a 16-bit read differs.
		   Read before the write below: right after it, the upper byte
		   still holds the zero just written. */
		reg20 = SPD_REG16(SPD_R_20);
		dev9_third_party = reg20 != 1;
		SPD_REG8(SPD_R_20) = 1;
#ifdef DEV9_DEBUG
		reg20_after = SPD_REG16(SPD_R_20);
#endif
		DEV9_REG16(DEV9_R_1464) = type;
	}
	rev = SPD_REG8(SPD_R_REV);
	cpu_set_status(dev9_status);
	DPRINTF(("dev9_init: SPEED revision %x\n", rev));
#ifdef DEV9_DEBUG
	if (type == DEV9_TYPE_EXPBAY) {
		DPRINTF(("dev9_init: SPEED register 0x20 %04x, then %04x: %s\n", reg20, reg20_after,
		    dev9_third_party ? "third-party adapter" : "Sony adapter"));
	}
#endif
	cpu_set_status(dev9_kstatus);
	SPD_REG8(SPD_R_66) = 1;
	SPD_REG8(SPD_R_IF_CTRL) = SPD_IF_INIT;
	SPD_REG8(SPD_R_IF_CTRL) = SPD_IF_INIT | SPD_IF_UDMA;
	SPD_REG8(SPD_R_PIO_MODE) = SPD_TIMING_PIO4;
	SPD_REG8(SPD_R_MWDMA_MODE) = SPD_TIMING_MWDMA2;
	SPD_REG8(SPD_R_UDMA_MODE) = SPD_TIMING_UDMA4;
	SPD_REG8(SPD_R_INTR_ENA) = SPD_INTR_ATA0;
}
