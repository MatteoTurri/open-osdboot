/* SIF commands, the EE end of the command channel to the IOP, and the SBIOS
 * calls on it. Packets from the IOP arrive by DMA on channel 5 and are
 * dispatched to the system (bit 31 set) or user handler tables. */

#include "sif.h"

#define SIF_CMD_INDEX(cid) ((cid) & ~SIF_CMDI_SYSTEM)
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

/* the IOP's packet buffer, which the boot loader writes into the header */
extern void *sbios_subaddr;

static int _cmd_init_check = 0;
static u_long128 _pckt_buffer[SIF_DMA_QWORDS];
static u_long128 _send_buffer[4];
static sceSifCmdCSData _csdata;
static struct sif_cmd_data sif_cmd_data;
static int sif0_handleid;           /* unused, but part of the layout */
static sceSifCmdData _sys_buffer[SYS_CMD_HANDLER_MAX];
static u_int soft_reg[SIF_SREG_MAX];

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

int sceSifInitCmd(void)
{
	u_int flags;
	int i;

	DI(flags);
	if (_cmd_init_check) {
		EI(flags);
		return 0;
	}
	_cmd_init_check = 1;
	sif_cmd_data.pktbuf = (void *)KSEG1ADDR(_pckt_buffer);
	sif_cmd_data.sendbuf = (void *)KSEG1ADDR(_send_buffer);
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
	_sys_buffer[SIF_CMD_INDEX(SIF_CMDC_CHANGE_SADDR)].func = _change_addr;
	_sys_buffer[SIF_CMD_INDEX(SIF_CMDC_CHANGE_SADDR)].data = &sif_cmd_data;
	_sys_buffer[SIF_CMD_INDEX(SIF_CMDC_SET_SREG)].func = _set_sreg;
	_sys_buffer[SIF_CMD_INDEX(SIF_CMDC_SET_SREG)].data = &sif_cmd_data;
	EI(flags);

	/* The loader supplied the IOP buffer. Advertise the EE buffer in return. */
	_csdata.newaddr = (void *)PHYSADDR(_pckt_buffer);
	sif_cmd_data.iopbuf = sbios_subaddr;
	sceSifSendCmd(SIF_CMDC_CHANGE_SADDR, &_csdata, sizeof(_csdata), 0, 0, 0);
	sceSifSetReg(SIF_SYSREG_SUBADDR, (u_int)sif_cmd_data.iopbuf);
	sceSifSetReg(SIF_SYSREG_MAINADDR, (u_int)&sif_cmd_data);
	return 0;
}

void sceSifExitCmd(void)
{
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
		sif_cmd_data.sys_cmd_handlers[SIF_CMD_INDEX(pos)].func = f;
		sif_cmd_data.sys_cmd_handlers[SIF_CMD_INDEX(pos)].data = data;
	} else {
		sif_cmd_data.usr_cmd_handlers[pos].func = f;
		sif_cmd_data.usr_cmd_handlers[pos].data = data;
	}
}

void sceSifRemoveCmdHandler(u_int pos)
{
	if (pos & SIF_CMDI_SYSTEM) {
		sif_cmd_data.sys_cmd_handlers[SIF_CMD_INDEX(pos)].func = 0;
	} else {
		sif_cmd_data.usr_cmd_handlers[pos].func = 0;
	}
}

/* Sends any extra data before the command so the IOP can use it on arrival. */
static u_int _sceSifSendCmd(u_int cid, int mode, void *pp, int ps, void *src, void *dest, int size)
{
	sceSifDmaData dmat[2];
	sceSifCmdHdr *hdr = pp;
	int count;

	if (ps < (int)sizeof(*hdr) || ps > SIF_DMA_PAYLOAD * QWORD_SIZE) {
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
	hdr->fcode = cid;
	hdr->psize = ps;
	dmat[count].data = (u_int)pp;
	dmat[count].addr = (u_int)sif_cmd_data.iopbuf;
	dmat[count].size = ps;
	dmat[count].mode = SIF_DMA_ERT | SIF_DMA_INT_O;
	count++;
	sceSifWriteBackDCache(pp, ps);
	if (!(mode & SIF_CMDM_INTR)) {
		return sceSifSetDma(dmat, count);
	}
	return isceSifSetDma(dmat, count);
}

u_int sceSifSendCmd(u_int cid, void *pp, int ps, void *src, void *dest, int size)
{
	return _sceSifSendCmd(cid, 0, pp, ps, src, dest, size);
}

u_int isceSifSendCmd(u_int cid, void *pp, int ps, void *src, void *dest, int size)
{
	return _sceSifSendCmd(cid, SIF_CMDM_INTR, pp, ps, src, dest, size);
}

/* The handler of DMA channel 5, which the kernel calls (SB_SIFCMDINTRHDLR):
 * copies the packet out of the buffer and calls its handler. */
void _sceSifCmdIntrHdlr(int ch)
{
	u_long128 packet[SIF_DMA_QWORDS];
	volatile sceSifCmdHdr *hdr;
	u_long128 *pktbuf;
	sceSifCmdHandler func;
	int n, i;
	struct sif_cmd_data *cd = &sif_cmd_data;

	hdr = cd->pktbuf;
	n = hdr->psize;
	if (n == 0) {
		return;
	}
	hdr->psize = 0;
	pktbuf = (u_long128 *)hdr;
	n = QWORD_COUNT(n);
	for (i = 0; i < n; i++) {
		packet[i] = *pktbuf++;
	}
	isceSifSetDChain();
	hdr = (volatile sceSifCmdHdr *)packet;
	if (hdr->fcode & SIF_CMDI_SYSTEM) {
		n = SIF_CMD_INDEX(hdr->fcode);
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
}

/* Writes the data cache lines over [ptr, ptr + size) back to memory and
 * invalidates them, before the IOP reads the area by DMA. */
void sceSifWriteBackDCache(void *ptr, int size)
{
	u_int flags;

	DI(flags);
	__asm__ __volatile__(".set\tnoreorder\n\t"
	                     "li\t$25, 0xffffffc0\n\t"       /* a 64-byte line */
	                     "blez\t%1, 4f\n\t"
	                     "addu\t$10, %0, %1\n\t"
	                     "and\t$8, %0, $25\n\t"          /* the first line */
	                     "addiu\t$10, $10, -1\n\t"
	                     "and\t$9, $10, $25\n\t"         /* the last line */
	                     "subu\t$10, $9, $8\n\t"
	                     "srl\t$11, $10, 6\n\t"
	                     "addiu\t$11, $11, 1\n\t"        /* the number of lines */
	                     "andi\t$9, $11, 7\n\t"
	                     "beq\t$9, $0, 2f\n\t"
	                     "srl\t$10, $11, 3\n"
	                     "1:\n\t"                        /* the lines over a multiple of eight, one at a time */
	                     "sync\n\t"
	                     "cache\t0x18, 0($8)\n\t"
	                     "sync\n\t"
	                     "addiu\t$9, $9, -1\n\t"
	                     "bgtz\t$9, 1b\n\t"
	                     "addiu\t$8, $8, 64\n"
	                     "2:\n\t"                        /* the others eight at a time */
	                     "beq\t$10, $0, 4f\n"
	                     "3:\n\t"
	                     "addiu\t$10, $10, -1\n\t"
	                     "sync\n\t"
	                     "cache\t0x18, 0($8)\n\t"
	                     "sync\n\t"
	                     "cache\t0x18, 64($8)\n\t"
	                     "sync\n\t"
	                     "cache\t0x18, 128($8)\n\t"
	                     "sync\n\t"
	                     "cache\t0x18, 192($8)\n\t"
	                     "sync\n\t"
	                     "cache\t0x18, 256($8)\n\t"
	                     "sync\n\t"
	                     "cache\t0x18, 320($8)\n\t"
	                     "sync\n\t"
	                     "cache\t0x18, 384($8)\n\t"
	                     "sync\n\t"
	                     "cache\t0x18, 448($8)\n\t"
	                     "sync\n\t"
	                     "bgtz\t$10, 3b\n\t"
	                     "addiu\t$8, $8, 512\n"
	                     "4:\n\t"
	                     ".set\treorder"
	    : /* no outputs */
	    : "r"(ptr), "r"(size)
	    : "$8", "$9", "$10", "$11", "$25", "memory");
	EI(flags);
}

/*
 * The SBIOS calls
 */

int sbcall_sifinitcmd(void *arg)
{
	return sceSifInitCmd();
}

int sbcall_sifexitcmd(void *arg)
{
	sceSifExitCmd();
	return 0;
}

int sbcall_sifsendcmd(struct sb_sifsendcmd_arg *arg)
{
	return _sceSifSendCmd(arg->fid, 0, arg->pp, arg->ps, arg->src, arg->dest, arg->size);
}

int sbcall_sifcmdintrhdlr(void *arg)
{
	_sceSifCmdIntrHdlr(0);
	return 0;
}

int sbcall_sifaddcmdhandler(struct sb_sifaddcmdhandler_arg *arg)
{
	sceSifAddCmdHandler(arg->fid, arg->func, arg->data);
	return 0;
}

int sbcall_sifremovecmdhandler(struct sb_sifremovecmdhandler_arg *arg)
{
	sceSifRemoveCmdHandler(arg->fid);
	return 0;
}

int sbcall_sifsetcmdbuffer(struct sb_sifsetcmdbuffer_arg *arg)
{
	return (int)sceSifSetCmdBuffer(arg->db, arg->size);
}

int sbcall_sifcmd_reserved39(void *arg)
{
	return 0;
}

int sbcall_sifcmd_reserved40(void *arg)
{
	return 0;
}

int sbcall_sifcmd_reserved41(void *arg)
{
	return 0;
}

int sbcall_sifcmd_reserved42(void *arg)
{
	return 0;
}
