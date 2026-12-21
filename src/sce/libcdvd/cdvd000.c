/* libcdvd: drive initialization, callbacks and commands sent to CDVDFSV. */

#include <stdio.h>
#include <string.h>
#include <eekernel.h>
#include <sifcmd.h>
#include <sifrpc.h>
#include <libcdvd.h>
#include "libcdvd_internal.h"

#define CD_SYNC_TICKS       60      /* the wait between two checks of a command in progress */

#define CD_CBFUNC_EXIT      (-1)
#define CD_NCMD_BUSY()      (_sceCd_c_cb_sem || sceSifCheckStatRpc(&_sceCd_cd_ncmd.rpcd))
#define CD_READY_ERROR(mode) ((mode) == CD_READY_REGISTER ? -1 : SCECdNotReady)

#define CD_RPC_ALIGN __attribute__((aligned(CD_EE_CACHE_LINE)))
#define CD_NCMD_CALL(cmd, src, len) \
    sceSifCallRpc(&_sceCd_cd_ncmd, (cmd), 0, (src), (len), _sceCd_ncmdrdata, sizeof(int), 0, 0)

static char __ps2_libinfo__[16] = "PsIIlibcdvd ....";

int SCE_CD_debug = 0;
static int cb_thid = 0;                 /* callback thread, 0 if none */
static int scmd_sema_keep_cmd = 0;      /* S command holding the semaphore */
static int ncmd_sema_keep_cmd = 0;      /* N command holding the semaphore */

/* The RPC end functions signal the semaphores in interrupt context. */
static volatile int cb_semid = -1;      /* wakes the callback thread */
static volatile int Init_seq = 0;       /* blocks power-off callbacks during the init RPC and handler installation */
volatile int _sceCd_ncmd_semid = -1;
volatile int _sceCd_scmd_semid = -1;
volatile int _sceCd_c_cb_sem = 0;       /* an N command waits for its callback */
volatile int _sceCd_ee_read_mode = 0;

/* A negative flag means the server or handler still needs to be set up. */
static int _ncmd_bind = -1;
static int _icmd_bind = -1;             /* the power-off command handler */
static int _sf_bind = -1;
static int _scmd_dr_bind = -1;
static int _scmd_bind = -1;
static int _it_bind = -1;
static int c_cnt = 0;                   /* calls of sceCdInit */
volatile int sceCdCbfunc_num = CD_CBFUNC_IDLE;    /* N command in progress */
volatile int sceCdCbfunc_number = CD_CBFUNC_IDLE; /* saved for the callback thread */

/* Each buffer below starts on a cache line boundary. */
int _sceCd_ncmdrdata[24] CD_RPC_ALIGN = { 0 };  /* reply of the N server */
u_char _sceCd_ncmdsdata[0x1000] CD_RPC_ALIGN = { 0 };
struct cd_rdata _sceCd_rd_intr_data CD_RPC_ALIGN = { 0 }; /* unused, but part of the layout */
int _sceCd_Read_cur_pos[4] CD_RPC_ALIGN = { 0 }; /* unused, but part of the layout */
sceSifClientData _sceCd_cd_ncmd = { { 0 } };
union cd_rpc_reply _sceCd_scmdrdata CD_RPC_ALIGN = { 0 };
u_char _sceCd_scmdsdata[CD_SCMD_BUFFER_SIZE] CD_RPC_ALIGN = { 0 };
sceSifClientData _sceCd_cd_scmd = { { 0 } };
static sceSifClientData cdrdsf __attribute__((aligned(64)));
static sceSifClientData cdit;
static sceSifClientData cddr;
static struct cd_search _sf_data __attribute__((aligned(64)));
static int sfrdata __attribute__((aligned(64)));
static int _i_mode __attribute__((aligned(64)));
static int _dr_mode;
static void (*sceCdCbfunc)(int) __attribute__((aligned(64)));
static void (*sceCdPoffCbfunc)(void *);
static void *sceCdPoffCbdata;
static volatile int sceCdPoffCbfunc_num;
static int my_thid;                     /* thread queried before issuing a command */
static struct ThreadParam my_th_info;
static struct ThreadParam cb_tp;
extern char _gp[];

/* signals the semaphore sceCdDelayThread waits on */
void CB_DelayTh(int id, u_short time, void *sema)
{
	iSignalSema((int)sema);
	ExitHandler();
}

void sceCdDelayThread(u_short ticks)
{
	struct SemaParam sp;
	int sema;

	sp.initCount = 0;
	sp.maxCount = 1;
	sp.option = 0;
	sema = CreateSema(&sp);
	SetAlarm(ticks, CB_DelayTh, (void *)sema);
	WaitSema(sema); /* NOTE: bug: a failed SetAlarm leaves the thread waiting */
	DeleteSema(sema);
}

int *sceCdCallback(void (*func)(int))
{
	void (*old)(int);

	if (sceCdSync(CD_SYNC_CHECK)) {
		return 0;
	}
	DIntr();
	old = sceCdCbfunc;
	sceCdCbfunc = func;
	EIntr();
	return (int *)old;
}

void _sceCd_cd_callback(void *data)
{
	sceCdCbfunc_num = *(int *)data;
	sceCdCbfunc_number = sceCdCbfunc_num;
	if (sceCdCbfunc_num == CD_CBFUNC_SILENT) {
		sceCdCbfunc_num = CD_CBFUNC_IDLE;
		_sceCd_c_cb_sem = 0;
		return;
	}
	iSignalSema(_sceCd_ncmd_semid);
	if (cb_thid && sceCdCbfunc) {
		iSignalSema(cb_semid);
	} else {
		_sceCd_c_cb_sem = 0;
	}
	sceCdCbfunc_num = CD_CBFUNC_IDLE;
}

/* runs the callback of the N commands */
void _Cdvd_cbLoop(void *arg)
{
	while (1) {
		WaitSema(cb_semid);
		if (sceCdCbfunc_num == CD_CBFUNC_EXIT) {
			_sceCd_c_cb_sem = 0;
			cb_thid = 0;
			sceCdCbfunc_num = CD_CBFUNC_IDLE;
			sceCdPoffCbfunc_num = CD_CBFUNC_IDLE; /* redundant as written */
			ExitDeleteThread();
		}
		DPRINTF(("sceCdCbfunc= %d sceCdCbfunc_num= %d\n", sceCdCbfunc, sceCdCbfunc_number));
		if (sceCdCbfunc && sceCdCbfunc_number != CD_CBFUNC_IDLE) {
			sceCdCbfunc(sceCdCbfunc_number);
		}
		_sceCd_c_cb_sem = 0;
	}
}

int sceCdInitEeCB(int cb_prio, void *stack_addr, int stack_size)
{
	int ret = 1;

	if (cb_thid == 0) {
		my_thid = GetThreadId();
		ReferThreadStatus(my_thid, &my_th_info);
		cb_tp.stackSize = stack_size;
		cb_tp.gpReg = _gp;
		cb_tp.entry = _Cdvd_cbLoop;
		cb_tp.stack = stack_addr;
		cb_tp.initPriority = cb_prio;
		cb_thid = CreateThread(&cb_tp);
		StartThread(cb_thid, 0);
	} else {
		ChangeThreadPriority(cb_thid, cb_prio);
		ret = 0;
	}
	return ret;
}

/* Copies the partial cache lines left out of the sector DMA. */
void _sceCd_cd_read_intr(void *data)
{
	struct cd_rdata *rd = UNCACHED(data);
	u_char *dest;
	int i;

	if (rd->head_size > 0) {
		dest = rd->head_dest;
		for (i = 0; i < rd->head_size; i++) {
			dest[i] = rd->head[i];
		}
	}
	if (rd->tail_size > 0) {
		dest = rd->tail_dest;
		for (i = 0; i < rd->tail_size; i++) {
			dest[i] = rd->tail[i];
		}
	}
	_sceCd_cd_callback((void *)&sceCdCbfunc_num);
}

void cmd_sem_init(void)
{
	struct SemaParam sp;

	if (_sceCd_ncmd_semid != -1 && _sceCd_scmd_semid != -1) {
		return;
	}
	sp.option = 0;
	sp.initCount = 1;
	sp.maxCount = 1;
	_sceCd_ncmd_semid = CreateSema(&sp);
	_sceCd_scmd_semid = CreateSema(&sp);
	sp.initCount = 0;
	cb_semid = CreateSema(&sp);
	_sceCd_c_cb_sem = 0;
}

void cdvd_exit(void)
{
	if (cb_thid) {
		sceCdCbfunc_num = CD_CBFUNC_EXIT;
		SignalSema(cb_semid);
	}
	DeleteSema(_sceCd_ncmd_semid);
	DeleteSema(_sceCd_scmd_semid);
	DeleteSema(cb_semid);
	DIntr();
	sceSifRemoveCmdHandler(CD_POFF_CMD);
	EIntr();
}

int *sceCdPOffCallback(void (*func)(void *), void *addr)
{
	void (*old)(void *);

	if (_icmd_bind < 0) {
		PowerOffCB();
	}
	DIntr();
	old = sceCdPoffCbfunc;
	sceCdPoffCbfunc = func;
	sceCdPoffCbdata = addr;
	EIntr();
	return (int *)old;
}

static void _sceCd_Poff_Intr(void *pkt, void *data)
{
	if (sceCdPoffCbfunc && Init_seq == 0) {
		sceCdPoffCbfunc(sceCdPoffCbdata);
	}
}

int PowerOffCB(void)
{
	Init_seq = 1;
	DIntr();
	sceSifAddCmdHandler(CD_POFF_CMD, _sceCd_Poff_Intr, 0);
	EIntr();
	Init_seq = 0;
	_icmd_bind = 1;
	return 1;
}

#define CD_WAIT_BIND(delay) { \
	delay = CD_BIND_DELAY; \
	while (delay--) \
		; \
}

/* A bind can succeed with no server if the IOP has yet to register it. */
#define CD_BIND(client, server, flag, error) { \
	int delay; \
	if ((flag) < 0) { \
		while (1) { \
			if (sceSifBindRpc(&(client), (server), 0) < 0) { \
				DPRINTF((error)); \
				CD_WAIT_BIND(delay); \
				continue; \
			} \
			if ((client).serve) { \
				(flag) = 0; \
				break; \
			} \
			CD_WAIT_BIND(delay); \
		} \
	} \
}

int sceCdSearchFile(sceCdlFILE *fp, const char *name)
{
	int ret;
	int i;

	cmd_sem_init();
	if (_sceCd_ncmd_semid != PollSema(_sceCd_ncmd_semid)) {
		return 0;
	}
	ncmd_sema_keep_cmd = CD_NFUNC_SEARCH;
	ReferThreadStatus(my_thid, &my_th_info);
	if (sceCdSync(CD_SYNC_CHECK)) {
		SignalSema(_sceCd_ncmd_semid);
		return 0;
	}
	sceSifInitRpc(0);
	CD_BIND(cdrdsf, CD_SERVER_SEARCH, _sf_bind, "Libcdvd bind err CdSearchFile\n");
	for (i = 0; i < CD_SEARCH_PATH_SIZE; i++) {
		if ((_sf_data.name[i] = name[i]) == 0) {
			break;
		}
	}
	if (i == CD_SEARCH_PATH_SIZE) {
		_sf_data.name[CD_SEARCH_PATH_SIZE - 1] = 0;
	}
	/* CDVDFSV sends the directory entry by DMA and the result by RPC. */
	_sf_data.dest = &_sf_data;
	DPRINTF(("ee call cmd search %s\n", _sf_data.name));
	sceSifWriteBackDCache(&_sf_data, sizeof(_sf_data));
	if (sceSifCallRpc(&cdrdsf, 0, 0, &_sf_data, sizeof(_sf_data), &sfrdata, sizeof(sfrdata), 0, 0) < 0) {
		SignalSema(_sceCd_ncmd_semid);
		return 0;
	}
	memcpy(fp, UNCACHED(&_sf_data.file), sizeof(sceCdlFILE));
	DPRINTF(("search name %s\n", fp->name));
	DPRINTF(("search size %d\n", fp->size));
	DPRINTF(("search loc lbn %d\n", fp->lsn));
	ret = *(int *)UNCACHED(&sfrdata);
	SignalSema(_sceCd_ncmd_semid);
	return ret;
}

/* Takes the N command semaphore for func and binds the server. */
int _sceCd_ncmd_prechk(int func)
{
	cmd_sem_init();
	if (_sceCd_ncmd_semid != PollSema(_sceCd_ncmd_semid)) {
		DPRINTF(("Ncmd fail sema cur_cmd:%d keep_cmd:%d\n", func, ncmd_sema_keep_cmd));
		return 0;
	}
	ncmd_sema_keep_cmd = func;
	ReferThreadStatus(my_thid, &my_th_info);
	if (sceCdSync(CD_SYNC_CHECK)) {
		SignalSema(_sceCd_ncmd_semid);
		return 0;
	}
	sceSifInitRpc(0);
	CD_BIND(_sceCd_cd_ncmd, CD_SERVER_NCMD, _ncmd_bind, "Libcdvd bind err N CMD\n");
	return 1;
}

int sceCdNcmdDiskReady(void)
{
	int ret;

	if (_sceCd_ncmd_prechk(CD_NFUNC_DISKREADY) == 0) {
		return 0;
	}
	if (CD_NCMD_CALL(CD_NCMD_DISKREADY, 0, 0) < 0) {
		SignalSema(_sceCd_ncmd_semid);
		return 0;
	}
	ret = *(int *)UNCACHED(_sceCd_ncmdrdata);
	SignalSema(_sceCd_ncmd_semid);
	return ret;
}

/* Waits for both the N command and its callback, or returns 1 while either is pending. */
int sceCdSync(int mode)
{
	if (mode == CD_SYNC_WAIT) {
		DPRINTF(("N cmd wait\n"));
		while (CD_NCMD_BUSY()) {
			sceCdDelayThread(CD_SYNC_TICKS);
		}
	} else {
		if (CD_NCMD_BUSY()) {
			return 1;
		}
	}
	return 0;
}

int sceCdSyncS(int mode)
{
	if (mode == CD_SYNC_WAIT) {
		DPRINTF(("S cmd wait\n"));
		while (sceSifCheckStatRpc(&_sceCd_cd_scmd.rpcd)) {
			sceCdDelayThread(CD_SYNC_TICKS);
		}
	} else {
		return sceSifCheckStatRpc(&_sceCd_cd_scmd.rpcd);
	}
	return 0;
}

/* Takes the S command semaphore for func and binds the server. */
int _sceCd_scmd_prechk(int func)
{
	cmd_sem_init();
	if (_sceCd_scmd_semid != PollSema(_sceCd_scmd_semid)) {
		DPRINTF(("Scmd fail sema cur_cmd:%d keep_cmd:%d\n", func, scmd_sema_keep_cmd));
		return 0;
	}
	scmd_sema_keep_cmd = func;
	ReferThreadStatus(my_thid, &my_th_info);
	if (sceCdSyncS(CD_SYNC_CHECK)) {
		SignalSema(_sceCd_scmd_semid);
		return 0;
	}
	sceSifInitRpc(0);
	CD_BIND(_sceCd_cd_scmd, CD_SERVER_SCMD, _scmd_bind, "Libcdvd bind err S cmd\n");
	return 1;
}

int sceCdInit(int init_mode)
{
	int ret;
	int delay;

	if (sceCdSyncS(CD_SYNC_CHECK)) {
		return 0;
	}
	sceSifInitRpc(0);
	my_thid = GetThreadId();
	Init_seq = 1;
	_sf_bind = -1;
	_ncmd_bind = -1;
	_scmd_bind = -1;
	_scmd_dr_bind = -1;
	_sceCd_ee_read_mode = 0; /* redundant as written */
	_it_bind = -1; /* redundant as written */
	_icmd_bind = -1;
	c_cnt++;
	while (1) {
		if ((ret = sceSifBindRpc(&cdit, CD_SERVER_INIT, 0)) < 0) {
			DPRINTF(("Libcdvd bind err %d CD_Init %d\n", ret, c_cnt));
			CD_WAIT_BIND(delay);
			continue;
		}
		if (cdit.serve) {
			break;
		}
		CD_WAIT_BIND(delay);
	}
	_it_bind = 0; /* redundant as written */
	_i_mode = init_mode;
	sceSifWriteBackDCache(&_i_mode, sizeof(_i_mode));
	if (sceSifCallRpc(&cdit, 0, 0, &_i_mode, sizeof(_i_mode), &_sceCd_scmdrdata.init, sizeof(_sceCd_scmdrdata.init),
	        0, 0)
	    < 0) {
		Init_seq = 0;
		return 0;
	}
	if (*(int *)UNCACHED(&_sceCd_scmdrdata.init.debug) != CD_DEBUG_NONE) { /* redundant as written */
		if (*(int *)UNCACHED(&_sceCd_scmdrdata.init.debug) == CD_DEBUG_ON) {
			SCE_CD_debug = 1;
		}
	}
	Init_seq = 0;
	switch (init_mode) {
	case SCECdEXIT:
		DPRINTF(("Libcdvd Exit\n"));
		cdvd_exit();
		_sceCd_ncmd_semid = -1;
		_sceCd_scmd_semid = -1;
		cb_semid = -1;
		break;
	case SCECdINIT:
	case SCECdINoD:
	default:
		cmd_sem_init();
		PowerOffCB();
		break;
	}
	return 1;
}

int sceCdDiskReady(int mode)
{
	int ret;

	DPRINTF(("DiskReady 0\n"));
	cmd_sem_init();
	if (_sceCd_scmd_semid != PollSema(_sceCd_scmd_semid)) {
		return SCECdNotReady;
	}
	if (sceCdSyncS(CD_SYNC_CHECK)) {
		SignalSema(_sceCd_scmd_semid);
		return CD_READY_ERROR(mode);
	}
	sceSifInitRpc(0);
	CD_BIND(cddr, CD_SERVER_DISKREADY, _scmd_dr_bind, "Libcdvd bind err CdDiskReady\n");
	_dr_mode = mode;
	sceSifWriteBackDCache(&_dr_mode, sizeof(_dr_mode));
	if (sceSifCallRpc(&cddr, 0, 0, &_dr_mode, sizeof(_dr_mode), &_sceCd_scmdrdata, sizeof(ret), 0, 0) < 0) {
		SignalSema(_sceCd_scmd_semid);
		return CD_READY_ERROR(mode);
	}
	DPRINTF(("DiskReady ended\n"));
	ret = CD_SCMD_RESULT;
	SignalSema(_sceCd_scmd_semid);
	return ret;
}

int sceCdMmode(int media)
{
	int *arg = (int *)_sceCd_scmdsdata;
	int ret;

	if (_sceCd_scmd_prechk(CD_SFUNC_MMODE) == 0) {
		return 0;
	}
	*arg = media;
	sceSifWriteBackDCache(arg, sizeof(*arg));
	if (CD_SCMD_CALL(CD_SCMD_MMODE, arg, sizeof(*arg), sizeof(ret)) < 0) {
		SignalSema(_sceCd_scmd_semid);
		return 0;
	}
	ret = CD_SCMD_RESULT;
	SignalSema(_sceCd_scmd_semid);
	return ret;
}

/* Copies a full input block even when the command uses fewer bytes. */
int sceCdApplySCmd(u_char cmd, const void *in, u_int in_size, void *out)
{
	struct cd_scmd_arg *arg = (struct cd_scmd_arg *)_sceCd_scmdsdata;

	WaitSema(_sceCd_scmd_semid);
	scmd_sema_keep_cmd = CD_SFUNC_APPLY;
	sceCdSyncS(CD_SYNC_WAIT);
	DPRINTF(("Apply_S_Cmd 0\n"));
	sceSifInitRpc(0);
	CD_BIND(_sceCd_cd_scmd, CD_SERVER_SCMD, _scmd_bind, "Libcdvd bind err S cmd\n");
	arg->cmd = cmd;
	arg->size = in_size;
	memcpy(arg->data, in, sizeof(arg->data));
	DPRINTF(("Apply_S_Cmd 1\n"));
	sceSifWriteBackDCache(arg, sizeof(*arg));
	while (CD_SCMD_CALL(CD_SCMD_SCMD, arg, sizeof(*arg), CD_SCMD_SHORT_REPLY_SIZE) < 0)
		;
	DPRINTF(("Apply_S_Cmd 2\n"));
	memcpy(out, UNCACHED(&_sceCd_scmdrdata), CD_SCMD_SHORT_REPLY_SIZE);
	SignalSema(_sceCd_scmd_semid);
	return 1;
}

/* Returns once the RPC succeeds, regardless of the drive result. */
int sceCdApplyNCmd(u_char cmd, const void *in, u_int in_size)
{
	struct cd_ncmd_arg *arg = (struct cd_ncmd_arg *)_sceCd_ncmdsdata;

	WaitSema(_sceCd_ncmd_semid);
	ncmd_sema_keep_cmd = CD_NFUNC_APPLY;
	sceCdSync(CD_SYNC_WAIT);
	DPRINTF(("Apply_N_Cmd 0\n"));
	sceSifInitRpc(0);
	CD_BIND(_sceCd_cd_ncmd, CD_SERVER_NCMD, _ncmd_bind, "Libcdvd bind err N cmd\n");
	arg->cmd = cmd;
	arg->size = in_size;
	memcpy(arg->data, in, in_size);
	DPRINTF(("Apply_N_Cmd 1\n"));
	sceSifWriteBackDCache(arg, sizeof(*arg));
	while (CD_NCMD_CALL(CD_NCMD_NCMD, arg, sizeof(*arg)) < 0)
		;
	DPRINTF(("Apply_N_Cmd 2\n"));
	SignalSema(_sceCd_ncmd_semid);
	return 1;
}
