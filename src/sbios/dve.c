/*
 * SB_SETDVE: set the mode of the digital video encoder, reset first, through
 * the serial interface that reaches its registers.
 */
#include "sbios.h"

/* the PCMCIA controller of the IOP; the revision tells the model */
#define PCIC_REV	((volatile u_short *)0xbf80146e)
#define PCIC_1470	((volatile u_short *)0xbf801470)
#define PCIC_1472	((volatile u_short *)0xbf801472)
#define PCIC_REV_TYPE_MASK 0xf0
#define PCIC_REV_PCMCIA	0x20
#define PCIC_REV_EXPBAY	0x30

/* the T10000's reset of the encoder */
#define T10K_DVE_RESET	((volatile u_int *)0xbf803218)

/* the serial interface to the encoder */
#define DVE_CMD		((volatile u_short *)0xba000000)
#define DVE_DEV		((volatile u_short *)0xba000002)
#define DVE_STAT	((volatile u_short *)0xba000006)
#define DVE_CLEAR	((volatile u_short *)0xba000008)
#define DVE_RESET	((volatile u_short *)0xba00000a)
#define DVE_ADDR	((volatile u_short *)0xba000010)
#define DVE_DATA	((volatile u_short *)0xba000012)

#define DVE_STAT_ERROR	0x01
#define DVE_STAT_DONE	0x02

#define DVE_DEVICE_ADDR 0x42
#define DVE_CMD_WRITE 0x82
#define DVE_RESET_DELAY 555
#define T10K_RESET_BIT 0x02

/* Mode selection and timing registers of the encoder. */
#define DVE_REG_77 0x77
#define DVE_REG_HD_TIMING 0x90
#define DVE_REG_MODE 0x91
#define DVE_REG_93 0x93
#define DVE_HD_1080I 0x04
#define DVE_HD_720P 0x06
#define DVE_OUT_VESA 0x01
#define DVE_OUT_480P 0x02
#define DVE_OUT_HD 0x03

struct sb_setdve_arg {
	int mode;
};

/* Indices used by the kernel for encoder modes. */
#define DVE_MODE_NTSC	0
#define DVE_MODE_PAL	1
#define DVE_MODE_VESA	2
#define DVE_MODE_480P	3
#define DVE_MODE_1080I	4
#define DVE_MODE_720P	5

/* the machine type, which the boot loader writes into the header */
extern int sbios_machtype;

static void dve_reset(void);
static int dve_write(int addr, int data);

/* After reset, NTSC and PAL skip these writes. */
static __inline__ void dve_prepare_mode(void)
{
	dve_write(DVE_REG_77, 0x11);
	dve_write(DVE_REG_93, 0x01);
}

int sbcall_setdve(struct sb_setdve_arg *arg)
{
	int mode = arg->mode;

	dve_reset();
	switch (mode) {
	case DVE_MODE_NTSC:
	case DVE_MODE_PAL:
		break;
	case DVE_MODE_VESA:
		dve_prepare_mode();
		dve_write(DVE_REG_MODE, DVE_OUT_VESA);
		break;
	case DVE_MODE_480P:
	case DVE_MODE_1080I:
	case DVE_MODE_720P:
		dve_prepare_mode();
		switch (mode) {
		case DVE_MODE_480P:
			dve_write(DVE_REG_MODE, DVE_OUT_480P);
			break;
		case DVE_MODE_1080I:
			dve_write(DVE_REG_HD_TIMING, DVE_HD_1080I);
			dve_write(DVE_REG_MODE, DVE_OUT_HD);
			break;
		case DVE_MODE_720P:
			dve_write(DVE_REG_HD_TIMING, DVE_HD_720P);
			dve_write(DVE_REG_MODE, DVE_OUT_HD);
			break;
		}
		break;
	}
	return 0;
}

/* pulse the encoder's reset line, wherever the model has it */
static void dve_reset(void)
{
	int i;
	int rev = *PCIC_REV & PCIC_REV_TYPE_MASK;

	if (sbios_machtype) {
		*T10K_DVE_RESET = T10K_RESET_BIT;
		*T10K_DVE_RESET = 0;
		for (i = 0; i < DVE_RESET_DELAY; i++)
			nop();
		*T10K_DVE_RESET = T10K_RESET_BIT;
	} else {
		switch (rev) {
		case PCIC_REV_PCMCIA:
			*PCIC_1470 = 0;
			*PCIC_1472 = 1;
			*PCIC_1472 = 0;
			for (i = 0; i < DVE_RESET_DELAY; i++)
				nop();
			*PCIC_1472 = 1;
			break;
		case PCIC_REV_EXPBAY:
			*DVE_RESET = 1;
			*DVE_RESET = 0;
			for (i = 0; i < DVE_RESET_DELAY; i++)
				nop();
			*DVE_RESET = 1;
			break;
		}
	}
}

/* write a register of the encoder: 0 once done, -1 on an error or a time-out */
static int dve_write(int addr, int data)
{
	int i, j;
	u_short stat;

	*DVE_CLEAR = DVE_STAT_DONE | DVE_STAT_ERROR;
	*DVE_STAT = DVE_STAT_DONE | DVE_STAT_ERROR;
	*DVE_ADDR = addr;
	*DVE_DATA = data;
	*DVE_DEV = DVE_DEVICE_ADDR;
	*DVE_CMD = DVE_CMD_WRITE;
	stat = *DVE_STAT;
	i = 0;
	while (!(stat & DVE_STAT_ERROR)) {
		if (stat & DVE_STAT_DONE)
			return 0;
		for (j = 0; j < 1000; j++)
			;
		if (++i > 99999)
			break;
		stat = *DVE_STAT;
	}
	return -1;
}
