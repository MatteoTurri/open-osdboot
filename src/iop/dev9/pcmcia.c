/*
 * The CXD9566, the DEV9 controller of the PCMCIA slot: the card in the slot,
 * its power and voltage, its CIS, and the interrupt of the slot.
 */

#include <kernel.h>
#include <stdio.h>
#include <speedregs.h>
#include "dev9priv.h"

/* the AIF of a development machine (T10K), which passes the slot's interrupt on */
#define AIF_REGBASE         0xb4000000
#define AIF_REG(off)        (*(volatile u_short *)(AIF_REGBASE + (off)))
#define AIF_IDENT           0x00
#define AIF_INTSR           0x04
#define AIF_INTEN           0x06

#define AIF_IDENT_VALUE     0xa1
#define AIF_INTR_PCMCIA     0x04

#define MACHINE_TYPE_MASK   0xfe

/* pcic_get_cardtype() */
#define PCIC_CARD_NONE      0
#define PCIC_CARD_16BIT     1
#define PCIC_CARD_CARDBUS   2

/* pcic_get_voltage(), the voltage the card asks for */
#define PCIC_VCC_NONE       0
#define PCIC_VCC_3V         1
#define PCIC_VCC_5V         2
#define PCIC_VCC_XV         3       /* a low voltage the slot cannot give */

#define PCIC_IMR_BASE       0x10

#define PCIC_POWER_DELAY    22000   /* for the supply to settle before the power is checked */
#define PCIC_SSBUS_DELAY    5000
#define PCIC_RESET_DELAY    500000

/* CIS tuple codes */
#define CISTPL_NULL         0x00
#define CISTPL_MANFID       0x20
#define CISTPL_END          0xff

/* the card's attribute memory, one byte in each halfword */
#define CIS_LINK_END        0xff
#define CIS_STRIDE          2
#define MANFID_BYTES        4
#define CIS_SIZE            0x1000

static int using_aif = 0;
static int pcic_cardtype;
static int pcic_voltage;

static int pcic_get_cardtype(void)
{
	switch (DEV9_REG(DEV9_R_1462) & CARD_STAT_CD) {
	case CARD_CD_LOW_BIT:
	case CARD_CD_HIGH_BIT:
		return PCIC_CARD_CARDBUS;
	case CARD_CD_INSERTED:
		return PCIC_CARD_16BIT;
	default: /* CARD_CD_ABSENT */
		return PCIC_CARD_NONE;
	}
}

static int pcic_get_voltage(void)
{
	switch (DEV9_REG(DEV9_R_1462) & (CARD_STAT_VS1 | CARD_STAT_VS2)) {
	case CARD_VS_BOTH_LOW:
	case CARD_STAT_VS2:
		return PCIC_VCC_3V;
	case CARD_STAT_VS1:
		return PCIC_VCC_XV;
	case CARD_STAT_VS1 | CARD_STAT_VS2:
		return PCIC_VCC_5V;
	}
	return PCIC_VCC_NONE; /* redundant as written */
}

/*
 * Powers the card at voltage, a PCIC_VCC_*; flag 1 also sets bit 4 of the
 * power register, whose meaning is not known. When the power does not come
 * up, turns it off again and returns -1.
 */
static int pcic_power(int voltage, int flag)
{
	u_short val;

	val = DEV9_REG(DEV9_R_POWER) & ~DEV9_POWER_SUPPLY_MASK;
	DEV9_REG(DEV9_R_POWER) = val;
	if (voltage == PCIC_VCC_3V) {
		val |= DEV9_POWER_VCC_3V;
	}
	if (voltage == PCIC_VCC_5V) {
		val |= DEV9_POWER_VCC_5V;
	}
	if (flag == 1) {
		val |= DEV9_POWER_BIT4;
	}
	DEV9_REG(DEV9_R_POWER) = val;
	DelayThread(PCIC_POWER_DELAY);
	if (DEV9_REG(DEV9_R_1462) & CARD_STAT_POWER_OK) {
		return 0;
	}
	DEV9_REG(DEV9_R_POWER) &= ~DEV9_POWER_SUPPLY_MASK;
	/* writing the change bits back clears them */
	DEV9_REG(DEV9_R_1464) = DEV9_REG(DEV9_R_1464);
	DEV9_REG(DEV9_R_1466) = DEV9_REG(DEV9_R_1466);
	return -1;
}

void pcic_set_1460(int val)
{
	DEV9_REG(DEV9_R_1460) = val & PCIC_WINDOW_MASK;
}

#define EXC1_BIT(n)         (1 << (n))
#define EXC1_MASK           0xff

/* Map the driver flags to EXC1. Bits 4 and 5 alias bits 0 and 1. */
void pcmcia_set_stat(int stat)
{
	u_short val = stat & DEV9_STAT_BIT(0);

	if (stat & DEV9_STAT_BIT(4)) {
		val |= EXC1_BIT(0);
	}
	if (stat & DEV9_STAT_BIT(1)) {
		val |= EXC1_BIT(1);
	}
	if (stat & DEV9_STAT_BIT(5)) {
		val |= EXC1_BIT(1);
	}
	if (stat & DEV9_STAT_BIT(2)) {
		val |= EXC1_BIT(3);
	}
	if (stat & DEV9_STAT_BIT(3)) {
		val |= EXC1_BIT(4);
	}
	if (stat & DEV9_STAT_BIT(9)) {
		val |= EXC1_BIT(5);
	}
	if (stat & DEV9_STAT_BIT(8)) {
		val |= EXC1_BIT(6);
	}
	if (stat & DEV9_STAT_BIT(10)) {
		val |= EXC1_BIT(7);
	}
	if (stat & DEV9_STAT_BIT(11)) {
		val |= EXC1_BIT(2);
	}
	DEV9_REG(DEV9_R_1476) = val & EXC1_MASK; /* redundant as written */
}

/* voltage is in volts, 3 or 5, unlike PCIC_VCC_* */
int pcic_ssbus_mode(int voltage)
{
	u_short stat = DEV9_REG(DEV9_R_1474) & SSBUS_MODE_MASK;

	switch (voltage) {
	case SSBUS_3V:
		pcic_set_1460(PCIC_1460_ATTR);
		if (stat) {
			return -1;
		}
		DEV9_REG(DEV9_R_1474) = SSBUS_3V_START;
		pcic_set_1460(PCIC_1460_SPD);
		SPD_REG8(SPD_R_20) = 1;
		DEV9_REG(DEV9_R_1474) = voltage;
		SSBUS_REG(SSBUS_DEV3_DELAY) = DEV3_PROBE_DELAY;
		break;
	case SSBUS_5V:
		pcic_set_1460(PCIC_1460_ATTR);
		if (stat) {
			return -1;
		}
		DEV9_REG(DEV9_R_1474) = voltage;
		pcic_set_1460(PCIC_1460_SPD);
		SPD_REG8(SPD_R_20) = 1;
		DEV9_REG(DEV9_R_1474) = SSBUS_5V_END;
		SSBUS_REG(SSBUS_DEV3_DELAY) = DEV3_PROBE_DELAY;
		break;
	default:
		return -1;
	}
	DelayThread(PCIC_SSBUS_DELAY);
	DEV9_REG(DEV9_R_POWER) &= ~DEV9_POWER_BIT0;
	return 0;
}

int pcmcia_device_probe(void)
{
	pcic_voltage = pcic_get_voltage();
	pcic_cardtype = pcic_get_cardtype();
	printf("dev9: %s pcmcia card detected. vcc = %dV\n",
	    pcic_cardtype == PCIC_CARD_CARDBUS     ? "CardBus"
	        : pcic_cardtype == PCIC_CARD_16BIT ? "16bit"
	                                           : "no",
	    pcic_voltage == PCIC_VCC_5V       ? SSBUS_5V
	        : pcic_voltage == PCIC_VCC_3V ? SSBUS_3V
	                                      : 0);
	if (pcic_voltage == PCIC_VCC_XV) {
		return -1;
	}
	if (pcic_cardtype != PCIC_CARD_16BIT) {
		return -1;
	}
	return 0;
}

int pcmcia_device_reset(void)
{
	if (DEV9_REG(DEV9_R_1462) & CARD_STAT_CD) {
		return -1;
	}
	DEV9_REG(DEV9_R_147E) = DEV9_INTR_MASKED;
	if (pcic_power(pcic_voltage, 1) < 0) {
		return -1;
	}
	DEV9_REG(DEV9_R_POWER) |= DEV9_POWER_BIT1;
	DelayThread(PCIC_RESET_DELAY);
	DEV9_REG(DEV9_R_POWER) |= DEV9_POWER_BIT0;
	DEV9_REG(DEV9_R_1464) = DEV9_REG(DEV9_R_1464);
	DEV9_REG(DEV9_R_1466) = DEV9_REG(DEV9_R_1466);
	return 0;
}

void pcmcia_card_stop(void)
{
	DEV9_REG(DEV9_R_POWER) = 0;
	DEV9_REG(DEV9_R_1474) = 0;
}

int pcmcia_card_find_manfid(u_int manfid)
{
	volatile u_char *cis, *start, *end, *next;
	u_char *body;
	u_int tuple, link, val;

	pcic_set_1460(PCIC_1460_ATTR);
	SSBUS_REG(SSBUS_DEV3_DELAY) = DEV3_DELAY_ATTR;
	start = (volatile u_char *)SPD_REGBASE;
	cis = start;
	end = start + CIS_SIZE;
	while (cis < end) {
		tuple = *cis;
		cis += CIS_STRIDE;
		if (tuple == CISTPL_NULL) {
			continue;
		}
		if (tuple == CISTPL_END) {
			break;
		}
		if (cis >= end) {
invalid:
			printf("dev9: invalid tuples (off=0x%x)\n", cis - start);
			return -1;
		}
		link = *cis;
		cis += CIS_STRIDE;
		/* a link of 0xff ends the chain */
		if (link == CIS_LINK_END) {
			break;
		}
		next = cis + link * CIS_STRIDE;
		if (next > end) {
			goto invalid;
		}
		if (tuple == CISTPL_MANFID) {
			if (cis + MANFID_BYTES * CIS_STRIDE > end) { /* NOTE: bug: ignores a short tuple length */
				goto invalid;
			}
			/* the manufacturer and the card codes, 16 bits each, little-endian */
			body = (u_char *)cis;
			val = (body[2] << 24) | (body[0] << 16) | (body[6] << 8) | body[4];
			if (val != manfid) {
				printf("dev9: unexpected MANFID (0x%08x)\n", val);
				return -1;
			}
			return 0;
		}
		cis = next;
	}
	printf("dev9: MANFID not found\n");
	return -1;
}

static int pcmcia_intr(void *unused)
{
	u_short cstc1, cstc2;

	cstc1 = DEV9_REG(DEV9_R_1464);
	cstc2 = DEV9_REG(DEV9_R_1466);
	if (using_aif) {
		if (!(AIF_REG(AIF_INTSR) & AIF_INTR_PCMCIA)) {
			printf("dev9: unknown dev9 interrupt\n");
			return 0;
		}
		AIF_REG(AIF_INTSR) = AIF_INTR_PCMCIA;
	}
	DEV9_REG(DEV9_R_1464) = DEV9_REG(DEV9_R_1464);
	DEV9_REG(DEV9_R_1466) = DEV9_REG(DEV9_R_1466);
	if ((cstc1 & CARD_STAT_CD) || (cstc2 & CARD_STAT_CD)) {
		if (p_dev9_intr_cb) {
			p_dev9_intr_cb(DEV9_INTR_CARD_CHANGE);
		}
		pcmcia_card_stop();
		pcmcia_device_probe();
	}
	if ((cstc1 & CARD_STAT_READY) || (cstc2 & CARD_STAT_READY)) {
		if (p_dev9_intr_cb) {
			p_dev9_intr_cb(DEV9_INTR_DEVICE);
		}
	} else {
		printf("dev9: dev9 interrupt, CSTC1:%04x, CSTC2:%04x\n", cstc1, cstc2);
	}
	DEV9_REG(DEV9_R_147E) = DEV9_INTR_MASKED;
	DEV9_REG(DEV9_R_147E) = DEV9_INTR_ENABLED;
	return 1;
}

int pcmcia_init(void)
{
	bootmode_t *mode;

	SSBUS_REG(SSBUS_COM_DELAY) = SSBUS_COMMON_DELAY;
	SSBUS_REG(SSBUS_DEV3_DELAY) = DEV3_DELAY_ATTR;
	SSBUS_REG(SSBUS_DEV9_DELAY) = DEV9_PROBE_DELAY;
	if ((mode = QueryBootMode(BOOT_MODE_MACHINE)) != NULL && (mode->value & MACHINE_TYPE_MASK) == MACHINE_T10K) {
		printf("dev9: T10K detected\n");
		if (AIF_REG(AIF_IDENT) != AIF_IDENT_VALUE) {
			printf("dev9: cannot detect AIF.\n");
			return NO_RESIDENT_END;
		}
		AIF_REG(AIF_INTEN) = AIF_INTR_PCMCIA;
		using_aif = 1;
	}
	if (DEV9_REG(DEV9_R_POWER) == 0) {
		DEV9_REG(DEV9_R_POWER) = 0;
		DEV9_REG(DEV9_R_147E) = DEV9_INTR_MASKED;
		DEV9_REG(DEV9_R_1460) = 0;
		DEV9_REG(DEV9_R_1474) = 0;
		DEV9_REG(DEV9_R_1464) = DEV9_REG(DEV9_R_1464);
		DEV9_REG(DEV9_R_1466) = DEV9_REG(DEV9_R_1466);
		DEV9_REG(DEV9_R_1468) = PCIC_IMR_BASE;
		DEV9_REG(DEV9_R_146A) = PCIC_IMR_BASE | CARD_STAT_READY;
		DEV9_REG(DEV9_R_147A) = DEV9_REG(DEV9_R_147C) = 1;
		pcic_voltage = pcic_get_voltage();
		pcic_cardtype = pcic_get_cardtype();
		if (speed_device_init() != 0) {
			return NO_RESIDENT_END;
		}
	} else {
		SSBUS_REG(SSBUS_DEV3_DELAY) = DEV3_PROBE_DELAY;
	}
	if (dev9_init() != 0) {
		return NO_RESIDENT_END;
	}
	CpuDisableIntr();
	RegisterIntrHandler(INUM_PCMCIA, HTYPE_C, pcmcia_intr, NULL);
	EnableIntr(INUM_PCMCIA);
	CpuEnableIntr();
	DEV9_REG(DEV9_R_147E) = DEV9_INTR_ENABLED;
	if (RegisterLibraryEntries(&_exp_dev9) != 0) {
		return NO_RESIDENT_END;
	}
	printf("dev9: CXD9566(pcmcia) driver start\n");
	return RESIDENT_END;
}
