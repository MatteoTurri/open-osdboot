/*
 * SIFCMD: SIF commands, the IOP's end of the command channel to the EE.
 * Packets from the EE arrive by DMA on SIF1 and are dispatched to the system
 * (bit 31 set) or user handler tables.
 */

#include <kernel.h>
#include <stdio.h>
#include <sif.h>
#include <sifcmd.h>
#include "sifcmdpriv.h"

static char __ps2_libinfo__[16] = "PsIIsifcmd  2340"; /* unused, but part of the layout */

ModuleInfo Module = { "IOP_SIF_rpc_interface", 0x0207 };

extern struct _iop_library _exp_sifcmd;

#define SYS_CMD_HANDLER_MAX     32
#define SIF_SREG_MAX            32      /* soft registers, 0 to 7 for the system */
#define SYS_CMD_INDEX(cid)       ((cid) & ~SIF_CMDI_SYSTEM)
#define PACKET_MAX              (16 * 7)

struct sif_cmd_data {
	void *pktbuf;               /* where the EE writes its packets */
	void *sendbuf;
	void *eebuf;                /* packet buffer on the EE */
	sceSifCmdData *sys_cmd_handlers;
	int nr_sys_handlers;
	sceSifCmdData *usr_cmd_handlers;
	int nr_usr_handlers;
	u_int *sregs;
	int evfid;                  /* the system status flag */
	sceSifDmaCallback sif1_func;  /* sceSifSetSif1CB */
	void *sif1_data;
};

static u_int _pckt_buffer[32];
static u_int _send_buffer[16];
static struct sif_cmd_data sif_cmd_data;
static sceSifCmdData _sys_buffer[SYS_CMD_HANDLER_MAX];
static u_int soft_reg[SIF_SREG_MAX];

static int _sceSifCmdIntrHdlr(void *arg);

static void _set_sreg(void *packet, void *data)
{
	sceSifCmdSRData *sr = packet;
	struct sif_cmd_data *cd = data;

	cd->sregs[sr->rno] = sr->value; /* NOTE: bug: no range check on the register number from the EE */
}

static void _change_addr(void *packet, void *data)
{
	sceSifCmdCSData *cs = packet;
	struct sif_cmd_data *cd = data;

	cd->eebuf = cs->newaddr;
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

/* The EE sends SIF_INIT_CMD first, then SIF_INIT_RPC once RPC is ready. */
static void _init_cmd(void *packet, void *data)
{
	sceSifCmdCSData *cs = packet;
	struct sif_cmd_data *cd = data;

	if (cs->chdr.opt == SIF_INIT_CMD) {
		iSetEventFlag(cd->evfid, STATUS_CMD_INIT);
		sceSifSetMSFlag(SIF_STAT_CMDINIT);
		cd->eebuf = cs->newaddr;
	} else {
		iSetEventFlag(cd->evfid, STATUS_RPC_INIT);
	}
}

int start(int argc, char *argv[])
{
	bootmode_t *mode;
	int i;

	mode = QueryBootMode(BOOT_MODE_ILOADP);
	if (mode != NULL) {
		if (mode->data[0] & ILOADP_SIF_INIT) {
			printf(" No SIF service(sifcmd)\n");
			return NO_RESIDENT_END;
		}
		if (mode->data[0] & ILOADP_NO_FILEIO) {
			printf(" No SIFCMD/RPC service\n");
			return NO_RESIDENT_END;
		}
	}
	if (!sceSifCheckInit()) {
		sceSifInit();
	}
	if (RegisterLibraryEntries(&_exp_sifcmd) != 0) {
		return NO_RESIDENT_END;
	}
	sif_cmd_data.pktbuf = _pckt_buffer;
	sif_cmd_data.sendbuf = _send_buffer;
	sif_cmd_data.eebuf = NULL;
	sif_cmd_data.sys_cmd_handlers = _sys_buffer;
	sif_cmd_data.nr_sys_handlers = SYS_CMD_HANDLER_MAX;
	sif_cmd_data.usr_cmd_handlers = NULL;
	sif_cmd_data.nr_usr_handlers = 0;
	sif_cmd_data.sregs = soft_reg;
	sif_cmd_data.sif1_func = NULL;
	sif_cmd_data.sif1_data = NULL;
	for (i = 0; i < SYS_CMD_HANDLER_MAX; i++) {
		_sys_buffer[i].func = NULL;
		_sys_buffer[i].data = NULL;
	}
	for (i = 0; i < SIF_SREG_MAX; i++) {
		soft_reg[i] = 0;
	}
	_sys_buffer[SYS_CMD_INDEX(SIF_CMDC_CHANGE_SADDR)].func = _change_addr;
	_sys_buffer[SYS_CMD_INDEX(SIF_CMDC_CHANGE_SADDR)].data = &sif_cmd_data;
	_sys_buffer[SYS_CMD_INDEX(SIF_CMDC_SET_SREG)].func = _set_sreg;
	_sys_buffer[SYS_CMD_INDEX(SIF_CMDC_SET_SREG)].data = &sif_cmd_data;
	sif_cmd_data.evfid = GetSystemStatusFlag();
	_sys_buffer[SYS_CMD_INDEX(SIF_CMDC_INIT_CMD)].func = _init_cmd;
	_sys_buffer[SYS_CMD_INDEX(SIF_CMDC_INIT_CMD)].data = &sif_cmd_data;
	RegisterIntrHandler(INUM_DMA_10, HTYPE_C, _sceSifCmdIntrHdlr, &sif_cmd_data);
	EnableIntr(INUM_DMA_10 | IMODE_DMA_IQE);
	sceSifSetSubAddr((u_int)_pckt_buffer);
	return RESIDENT_END;
}

int shutdown(void)
{
	int oldstat;

	DisableIntr(INUM_DMA_10, &oldstat);
	ReleaseIntrHandler(INUM_DMA_10);
	sifman_shutdown();
	return 0;
}

/* Tells the EE the commands are up and waits for its own end. */
void sceSifInitCmd(void)
{
	sceSifSetSMFlag(SIF_STAT_CMDINIT);
	WaitEventFlag(sif_cmd_data.evfid, STATUS_CMD_INIT, WEF_AND, NULL);
}

void sceSifExitCmd(void)
{
	int oldstat;

	DisableIntr(INUM_DMA_10, &oldstat);
	ReleaseIntrHandler(INUM_DMA_10);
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
		sif_cmd_data.sys_cmd_handlers[SYS_CMD_INDEX(pos)].func = NULL;
	} else {
		sif_cmd_data.usr_cmd_handlers[pos].func = NULL;
	}
}

/*
 * Sends the packet pp (ps bytes, 16 to 112) to the EE, after the optional
 * extra data src (size bytes) to dest.
 */
static u_int _sceSifSendCmd(u_int cid, int mode, void *pp, int ps, void *src, void *dest, int size,
    sceSifDmaCallback func, void *data)
{
	sceSifDmaData dmat[2];
	sceSifCmdHdr *hdr;
	int count;
	int oldstat;
	u_int id;

	if (ps < (int)sizeof(sceSifCmdHdr) || ps > PACKET_MAX) {
		return 0;
	}
	hdr = pp;
	count = 0;
	if (size > 0) {
		count = 1;
		dmat[0].data = (u_int)src;
		dmat[0].addr = (u_int)dest;
		dmat[0].size = size;
		dmat[0].mode = 0;
		hdr->dsize = size;
		hdr->daddr = (u_int)dest;
	} else {
		hdr->dsize = 0;
		hdr->daddr = 0;
	}
	hdr->psize = ps;
	hdr->fcode = cid;
	dmat[count].data = (u_int)pp;
	dmat[count].addr = (u_int)sif_cmd_data.eebuf;
	dmat[count].size = ps;
	dmat[count].mode = SIF_DMA_INT_O;
	count++;
	if (mode & SIF_CMDM_INTR) {
		if (mode & SIF_CMDM_FUNC) {
			id = sceSifSetDmaIntr(dmat, count, func, data);
		} else {
			id = sceSifSetDma(dmat, count);
		}
	} else {
		CpuSuspendIntr(&oldstat);
		if (mode & SIF_CMDM_FUNC) {
			id = sceSifSetDmaIntr(dmat, count, func, data);
		} else {
			id = sceSifSetDma(dmat, count);
		}
		CpuResumeIntr(oldstat);
	}
	return id;
}

u_int sceSifSendCmd(u_int cid, void *pp, int ps, void *src, void *dest, int size)
{
	return _sceSifSendCmd(cid, 0, pp, ps, src, dest, size, NULL, NULL);
}

u_int sceSifSendCmdIntr(u_int cid, void *pp, int ps, void *src, void *dest, int size, sceSifDmaCallback func,
    void *data)
{
	return _sceSifSendCmd(cid, SIF_CMDM_FUNC, pp, ps, src, dest, size, func, data);
}

u_int isceSifSendCmd(u_int cid, void *pp, int ps, void *src, void *dest, int size)
{
	return _sceSifSendCmd(cid, SIF_CMDM_INTR, pp, ps, src, dest, size, NULL, NULL);
}

u_int isceSifSendCmdIntr(u_int cid, void *pp, int ps, void *src, void *dest, int size, sceSifDmaCallback func,
    void *data)
{
	return _sceSifSendCmd(cid, SIF_CMDM_INTR | SIF_CMDM_FUNC, pp, ps, src, dest, size, func, data);
}

void sceSifSetSif1CB(sceSifDmaCallback func, void *data)
{
	sif_cmd_data.sif1_func = func;
	sif_cmd_data.sif1_data = data;
}

void sceSifClearSif1CB(void)
{
	sif_cmd_data.sif1_func = NULL;
	sif_cmd_data.sif1_data = NULL;
}

/* SIF1 interrupt: copies the packet out of the buffer and calls its handler. */
static int _sceSifCmdIntrHdlr(void *arg)
{
	struct sif_cmd_data *cd = arg;
	u_int packet[PACKET_MAX / 4];
	volatile sceSifCmdHdr *hdr;
	u_int *pktbuf;
	sceSifCmdHandler func;
	int n, i;

	if (cd->sif1_func != NULL) {
		cd->sif1_func(cd->sif1_data);
	}
	hdr = cd->pktbuf;
	n = hdr->psize & 0xff; /* redundant as written */
	if (n == 0) {
		sceSifSetDChain();
		return 1;
	}
	hdr->psize = 0; /* the copy passed to the handler also has psize zero */
	pktbuf = (u_int *)hdr;
	n = (n + 3) / 4;
	for (i = 0; i < n; i++) {
		packet[i] = *pktbuf++; /* NOTE: bug: a packet over PACKET_MAX bytes overruns the local copy */
	}
	sceSifSetDChain();
	hdr = (volatile sceSifCmdHdr *)packet;
	if (hdr->fcode & SIF_CMDI_SYSTEM) { /* NOTE: bug: 1 to 8 bytes leave fcode uninitialized */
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
	return 1;
}
