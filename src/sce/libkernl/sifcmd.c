/* libkernl 2340: SIF commands, the EE end of the command channel to the IOP.
 * Packets from the IOP arrive by DMA on channel 5 and are dispatched to the
 * system (bit 31 set) or user handler tables. */

#include <eekernel.h>
#include <eeregs.h>
#include <sifcmd.h>
#include "libkernl_internal.h"

#define DMAC_SIF0           5

#define CMD_MAX_QWORDS      7
#define SYS_CMD_INDEX(cid)  ((cid) & ~SIF_CMDI_SYSTEM)

#define SYS_CMD_HANDLER_MAX 32
#define SIF_SREG_MAX        32      /* soft registers, 0 to 7 for the system */

struct sif_cmd_data {
	void *pktbuf;               /* where the IOP writes its packets */
	void *sendbuf;              /* _send_buffer, uncached */
	void *iopbuf;               /* packet buffer on the IOP */
	sceSifCmdData *sys_cmd_handlers;
	int nr_sys_handlers;
	sceSifCmdData *usr_cmd_handlers;
	int nr_usr_handlers;
	u_int *sregs;
};

static int _cmd_init_check = 0;
static u_long128 _pckt_buffer[8] __attribute__((aligned(64)));
static u_long128 _send_buffer[4] __attribute__((aligned(64)));
static sceSifCmdCSData _csdata __attribute__((aligned(64)));
static int sif0_handleid;
static struct sif_cmd_data sif_cmd_data;
static sceSifCmdData _sys_buffer[SYS_CMD_HANDLER_MAX] __attribute__((aligned(64)));
static u_int soft_reg[SIF_SREG_MAX] __attribute__((aligned(64)));

int _sceSifCmdIntrHdlr(int ch);

static void _set_sreg(void *packet, void *data)
{
	sceSifCmdSRData *sr = packet;
	struct sif_cmd_data *cd = data;

	cd->sregs[sr->rno] = sr->value;
}

static void _change_addr(void *packet, void *data)
{
	sceSifCmdCSData *cs = packet;
	struct sif_cmd_data *cd = data;

	cd->iopbuf = cs->newaddr;
}

u_int sceSifGetSreg(int rno)
{
	return soft_reg[rno];
}

u_int sceSifSetSreg(int rno, u_int value)
{
	return soft_reg[rno] = value;
}

void *sceSifGetDataTable(void)
{
	return &sif_cmd_data;
}

void sceSifInitCmd(void)
{
	int i;

	DI();
	if (_cmd_init_check) {
		EI();
		return;
	}
	_cmd_init_check = 1;
	sif_cmd_data.pktbuf = UNCACHED(_pckt_buffer);
	sif_cmd_data.sendbuf = UNCACHED(_send_buffer);
	sif_cmd_data.iopbuf = 0;
	sif_cmd_data.sys_cmd_handlers = _sys_buffer;
	sif_cmd_data.nr_sys_handlers = SYS_CMD_HANDLER_MAX;
	sif_cmd_data.usr_cmd_handlers = 0;
	sif_cmd_data.nr_usr_handlers = 0;
	sif_cmd_data.sregs = soft_reg;
	for (i = 0; i < SYS_CMD_HANDLER_MAX; i++) {
		_sys_buffer[i].func = 0;
		_sys_buffer[i].data = 0;
	}
	for (i = 0; i < SIF_SREG_MAX; i++) {
		soft_reg[i] = 0;
	}
	_sys_buffer[SYS_CMD_INDEX(SIF_CMDC_CHANGE_SADDR)].func = _change_addr;
	_sys_buffer[SYS_CMD_INDEX(SIF_CMDC_CHANGE_SADDR)].data = &sif_cmd_data;
	_sys_buffer[SYS_CMD_INDEX(SIF_CMDC_SET_SREG)].func = _set_sreg;
	_sys_buffer[SYS_CMD_INDEX(SIF_CMDC_SET_SREG)].data = &sif_cmd_data;
	EI();

	FlushCache(WRITEBACK_DCACHE);
	if (*D_STAT & D_STAT_CIS5_M) {
		*D_STAT = D_STAT_CIS5_M;
	}
	if (!(*D5_CHCR & D_CHCR_STR_M)) {
		sceSifSetDChain();
	}
	sif0_handleid = AddDmacHandler(DMAC_SIF0, _sceSifCmdIntrHdlr, 0);
	EnableDmac(DMAC_SIF0);

	sif_cmd_data.iopbuf = (void *)sceSifGetReg(SIF_SYSREG_SUBADDR);
	if (sif_cmd_data.iopbuf) {
		/* On an EE restart the IOP only needs the new buffer address. */
		_csdata.newaddr = _pckt_buffer;
		sceSifSendCmd(SIF_CMDC_CHANGE_SADDR, &_csdata, sizeof(_csdata), 0, 0, 0);
		return;
	}
	while (!(sceSifGetReg(SIF_SMFLG) & SIF_STAT_CMDINIT))
		;
	sif_cmd_data.iopbuf = (void *)sceSifGetReg(SIF_SMCOM);
	sceSifSetReg(SIF_SYSREG_SUBADDR, (u_int)sif_cmd_data.iopbuf);
	sceSifSetReg(SIF_SYSREG_MAINADDR, (u_int)&sif_cmd_data);
	_csdata.chdr.opt = SIF_INIT_CMD;
	_csdata.newaddr = _pckt_buffer;
	sceSifSendCmd(SIF_CMDC_INIT_CMD, &_csdata, sizeof(_csdata), 0, 0, 0);
}

void sceSifExitCmd(void)
{
	DisableDmac(DMAC_SIF0);
	RemoveDmacHandler(DMAC_SIF0, sif0_handleid);
	_cmd_init_check = 0;
}

sceSifCmdData *sceSifSetCmdBuffer(sceSifCmdData *db, int size)
{
	sceSifCmdData *old = sif_cmd_data.usr_cmd_handlers;

	sif_cmd_data.usr_cmd_handlers = db;
	sif_cmd_data.nr_usr_handlers = size;
	return old;
}

sceSifCmdData *sceSifSetSysCmdBuffer(sceSifCmdData *db, int size)
{
	sceSifCmdData *old = sif_cmd_data.sys_cmd_handlers;

	sif_cmd_data.sys_cmd_handlers = db;
	sif_cmd_data.nr_sys_handlers = size;
	return old;
}

void sceSifAddCmdHandler(u_int pos, sceSifCmdHandler f, void *data)
{
	if (pos & SIF_CMDI_SYSTEM) {
		sif_cmd_data.sys_cmd_handlers[SYS_CMD_INDEX(pos)].func = f;
		sif_cmd_data.sys_cmd_handlers[SYS_CMD_INDEX(pos)].data = data;
	} else {
		sif_cmd_data.usr_cmd_handlers[pos].func = f;
		sif_cmd_data.usr_cmd_handlers[pos].data = data;
	}
}

void sceSifRemoveCmdHandler(u_int pos)
{
	if (pos & SIF_CMDI_SYSTEM) {
		sif_cmd_data.sys_cmd_handlers[SYS_CMD_INDEX(pos)].func = 0;
	} else {
		sif_cmd_data.usr_cmd_handlers[pos].func = 0;
	}
}

/* Sends the packet pp (ps bytes, 16 to 112) to the IOP, after the optional
 * extra data src (size bytes) to dest. */
static u_int _sceSifSendCmd(u_int cid, int mode, void *pp, int ps, void *src, void *dest, int size)
{
	sceSifDmaData dmat[2];
	sceSifCmdHdr *hdr = pp;
	int count;

	if (ps < (int)sizeof(*hdr) || ps > (int)sizeof(u_long128) * CMD_MAX_QWORDS) {
		return 0;
	}
	count = 0;
	if (size > 0) {
		count = 1;
		dmat[0].data = (u_int)src;
		dmat[0].addr = (u_int)dest;
		dmat[0].size = size;
		dmat[0].mode = 0;
		hdr->dsize = size;
		hdr->daddr = (u_int)dest;
		if (mode & SIF_CMDM_WBDC) {
			sceSifWriteBackDCache(src, size);
		}
	} else {
		hdr->dsize = 0;
		hdr->daddr = 0;
	}
	dmat[count].data = (u_int)pp;
	dmat[count].addr = (u_int)sif_cmd_data.iopbuf;
	dmat[count].size = ps;
	hdr->psize = ps;
	hdr->fcode = cid;
	dmat[count].mode = SIF_DMA_ERT | SIF_DMA_INT_O;
	sceSifWriteBackDCache(pp, ps);
	count++;
	if (mode & SIF_CMDM_INTR) {
		return isceSifSetDma(dmat, count);
	}
	return sceSifSetDma(dmat, count);
}

u_int sceSifSendCmd(u_int cid, void *pp, int ps, void *src, void *dest, int size)
{
	return _sceSifSendCmd(cid, 0, pp, ps, src, dest, size);
}

u_int isceSifSendCmd(u_int cid, void *pp, int ps, void *src, void *dest, int size)
{
	return _sceSifSendCmd(cid, SIF_CMDM_INTR, pp, ps, src, dest, size);
}

/* Copies the packet before restarting DMA so the IOP can send another during dispatch. */
int _sceSifCmdIntrHdlr(int ch)
{
	u_long128 packet[CMD_MAX_QWORDS];
	volatile sceSifCmdHdr *hdr;
	volatile u_long128 *pktbuf;
	sceSifCmdHandler func;
	int n, i;
	struct sif_cmd_data *cd = &sif_cmd_data;

	EI();
	hdr = cd->pktbuf;
	n = hdr->psize;
	if (n == 0) {
		return 0;
	}
	n = (n + 15) / 16; /* round up to whole quadwords */
	hdr->psize = 0;
	pktbuf = cd->pktbuf;
	for (i = 0; i < n; i++) {
		packet[i] = *pktbuf++;
	}
	isceSifSetDChain();
	hdr = (volatile sceSifCmdHdr *)packet;
	if (hdr->fcode & SIF_CMDI_SYSTEM) {
		n = SYS_CMD_INDEX(hdr->fcode);
		if (n < cd->nr_sys_handlers) {
			func = cd->sys_cmd_handlers[n].func;
			if (func) {
				func(packet, cd->sys_cmd_handlers[n].data);
			}
		}
	} else {
		n = hdr->fcode;
		if (n < cd->nr_usr_handlers) {
			func = cd->usr_cmd_handlers[n].func;
			if (func) {
				func(packet, cd->usr_cmd_handlers[n].data);
			}
		}
	}
	ExitHandler();
	return 0;
}
