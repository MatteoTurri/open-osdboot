/* libkernl 2340: resetting the IOP. The reset command carries the argument string
 * for the IOP boot loader (a module list, or "rom0:UDNL <image>"). */

#include <eekernel.h>
#include <sifcmd.h>
#include <sifrpc.h>
#include <sifdev.h>
#include <stdio.h>
#include "libkernl_internal.h"

#define UDNL "rom0:UDNL "

extern sceSifCmdResetData reset_pkt __attribute__((aligned(64)));

/* Sends a counted argument without the terminator. The caller must keep it within reset_pkt.arg. */
int sceSifResetIop(const char *arg, int mode)
{
	sceSifDmaData dmat;
	u_int iopbuf;
	int i;

	sceSifStopDma();
	iopbuf = sceSifGetReg(SIF_SYSREG_SUBADDR);
	reset_pkt.flag = mode;
	for (i = 0; arg[i]; i++) {
		reset_pkt.arg[i] = arg[i];
	}
	reset_pkt.chdr.daddr = 0;
	reset_pkt.size = i;
	reset_pkt.chdr.fcode = SIF_CMDC_RESET_CMD;
	reset_pkt.chdr.dsize = 0;
	reset_pkt.chdr.psize = sizeof(reset_pkt);

	dmat.data = (u_int)&reset_pkt;
	dmat.addr = iopbuf;
	dmat.size = sizeof(reset_pkt);
	dmat.mode = SIF_DMA_ERT | SIF_DMA_INT_O;
	sceSifWriteBackDCache(&reset_pkt, sizeof(reset_pkt));
	/* Writing a set bit clears the corresponding IOP flag. */
	sceSifSetReg(SIF_SMFLG, SIF_STAT_BOOTEND);
	if (sceSifSetDma(&dmat, 1)) {
		sceSifSetReg(SIF_SMFLG, SIF_STAT_SIFINIT);
		sceSifSetReg(SIF_SMFLG, SIF_STAT_CMDINIT);
		sceSifSetReg(SIF_SYSREG_RPCINIT, 0);
		sceSifSetReg(SIF_SYSREG_SUBADDR, 0);
		return 1;
	}
	return 0;
}

int sceSifIsAliveIop(void)
{
	if (sceSifGetReg(SIF_SMFLG) & SIF_STAT_SIFINIT) {
		return 1;
	}
	return 0;
}

/* Polls for the end of boot. On success the next standard stream access reopens the TTY. */
int sceSifSyncIop(void)
{
	if (sceSifGetReg(SIF_SMFLG) & SIF_STAT_BOOTEND) {
		sceResetttyinit();
		return 1;
	}
	return 0;
}

int sceSifRebootIop(const char *img)
{
	char param[sizeof(reset_pkt.arg)];
	const char *udnl = UDNL;
	const char *end;
	char *out;

	for (end = img; *end; end++)
		;
	if (end + sizeof(UDNL) - img > sizeof(param)) {
		printf("too long parameter '%s'\n", img);
		return 0;
	}
	sceSifInitRpc(0);
	sceSifExitRpc();
	out = param;
	while (*udnl) {
		*out++ = *udnl++;
	}
	while (*img) {
		*out++ = *img++;
	}
	*out = 0;
	return sceSifResetIop(param, 0);
}
