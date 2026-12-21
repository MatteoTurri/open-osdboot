/*
 * SB_HALT: power the machine off through the CD/DVD drive's controller,
 * restart it by resetting the IOP and jumping to the boot ROM, or stop.
 */
#include "sbios.h"
#include "sifrpc.h"
#include <cdvd_rpc.h>

/* the PCMCIA controller of the IOP */
#define PCIC_1460	((volatile u_short *)0xbf801460)
#define PCIC_POWER	((volatile u_short *)0xbf80146c)

struct sb_halt_arg {
	int mode;
};

#define SB_HALT_MODE_PWROFF	0
#define SB_HALT_MODE_HALT	1
#define SB_HALT_MODE_RESTART	2

static void (*rom_reset)(void) = (void (*)(void))ROM_BASE;
static sceSifCmdResetData reset_pkt;

/* bound to the S command server: have the drive's controller cut the power */
static void poweroff_bound(void *data)
{
	sceSifCallRpc((sceSifClientData *)data, CD_SCMD_POWEROFF, SIF_RPCM_NOWAIT, 0, 0, 0, 0, 0, 0);
	__cli();
	while (1)
		;
}

int sbcall_halt(struct sb_halt_arg *arg)
{
	sceSifClientData cd;
	int mode = arg->mode;

	*PCIC_POWER &= ~1;
	*PCIC_1460 = 0;
	*PCIC_POWER = 0;

	switch (mode) {
	case SB_HALT_MODE_HALT:
		break;
	case SB_HALT_MODE_RESTART:
		reset_pkt.size = 0;
		reset_pkt.flag = 0;
		reset_pkt.arg[0] = '\0';
		__cli();
		if (sceSifSendCmd(SIF_CMDC_RESET_CMD, &reset_pkt, sizeof(reset_pkt), 0, 0, 0) == 0)
			break;
		sceSifSetReg(SIF_REG_SMFLAG, SIF_STAT_SIFINIT);
		sceSifSetReg(SIF_REG_SMFLAG, SIF_STAT_CMDINIT);
		(*rom_reset)();
		break;
	case SB_HALT_MODE_PWROFF:
		if (sceSifBindRpc(&cd, CD_SERVER_SCMD, 0, poweroff_bound, &cd) != 0)
			break;
		while (1)
			;
	}
	__cli();
	while (1)
		;
}
