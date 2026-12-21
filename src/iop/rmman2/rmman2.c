/*
 * RMMAN2: the remote control, through the receiver of the drive's mechanism
 * controller. A thread reads the receiver at each vertical blank and sends
 * what it got to a buffer of the EE.
 *
 * Here sceCdApplySCmd calls sceCdApplySCmd2 (slot 112), which skips the
 * delay after a successful command in slot 29.
 */

#include <kernel.h>
#include <sif.h>
#include <cdvdman.h>
#include <vblank.h>
#include "rmman2.h"

static char __ps2_libinfo__[16] = "PsIIrmman2  2349";    /* unused, but part of the layout */

ModuleInfo Module = { "rmman2", 0x0202 };

extern struct _iop_library _exp_rmman2;

/* the commands of the mechanism controller for the receiver */
#define SCMD_RM_READ        0x1e    /* the last code received */
#define SCMD_RM_IGNORE      0x1f    /* the receiver's IGNORE mode */
#define SCMD_RM_IRFEATURE   0x20    /* the IR feature byte, in reply[1] */

/* in the first byte of a reply: the command failed */
#define SCMD_ERROR          0x80

#define RM_CODE_SIZE        4       /* the code, after the status byte */

struct rm2_data {
	struct rm2_ee_data ee;      /* the record, as sent */
	u_char out[RM_DATA_SIZE];   /* the last code received, in its first 4 bytes */
	int state;                  /* RM_STATE_* */
	int rstate;                 /* unused, but part of the layout */
	u_int frame;                /* records sent */
	void *addr;                 /* the EE buffer */
	int connected;
};

static struct {
	struct rm2_data rm;
	int thid;                   /* the thread that reads the receiver */
	int evf;                    /* RM_EV_* */
	u_char init;                /* rmmanInit done */
	u_char open;                /* rmmanOpen done: the thread reads and sends */
} rmman;

static void rm_thread(void);
static int rm_poll(struct rm2_data *rm);
static int rm_send(struct rm2_data *rm);

int start(int argc, char *argv[])
{
	if (RegisterLibraryEntries(&_exp_rmman2) != 0) {
		return NO_RESIDENT_END;
	}
	if (!rm_rpc_start()) {
		return NO_RESIDENT_END;
	}
	rmman.init = 0;
	rmman.open = 0;
	return RESIDENT_END;
}

int rmmanInit(void)
{
	struct EventFlagParam evf_param;
	struct ThreadParam thread_param;

	evf_param.attr = EA_MULTI;
	evf_param.initPattern = 0;
	if ((rmman.evf = CreateEventFlag(&evf_param))
	    == 0) {    /* NOTE: bug: negative event and thread IDs pass these checks */
		return 0;
	}
	thread_param.attr = TH_C;
	thread_param.entry = rm_thread;
	thread_param.initPriority = RM_THREAD_PRIO;
	thread_param.stackSize = RM_STACK_SIZE;
	if ((rmman.thid = CreateThread(&thread_param)) == 0) {
		return 0;
	}
	StartThread(rmman.thid, 0);
	rmman.init = 1;
	return 1;
}

int rmmanOpen(void *addr, int *stat)
{
	*stat = 0;
	if (rmman.open) {
		return 0;
	}
	rmman.rm.state = RM_STATE_EXECCMD;
	rmman.rm.rstate = RM_RSTATE_COMPLETE;
	rmman.rm.addr = addr;
	rmman.open = 1;
	return 1;
}

int rmmanClose(void)
{
	if (!rmman.open) {
		return 0;
	}
	rmman.open = 0;
	return 1;
}

int rmmanEnd(void)
{
	u_long res;

	if (!rmman.init) {
		return 1;
	}
	if (rmman.open) {
		rmmanClose();
	}
	SetEventFlag(rmman.evf, RM_EV_EXIT);
	WaitEventFlag(rmman.evf, RM_EV_EXITED, WEF_AND | WEF_CLEAR, &res);
	DeleteEventFlag(rmman.evf);
	rmman.evf = 0;
	if (DeleteThread(rmman.thid) != 0) {
		return 0;
	}
	rmman.thid = 0;
	rmman.init = 0;
	return 1;
}

static void rm_thread(void)
{
	struct EventFlagInfo info;

	for (;;) {
		WaitVblankStart();
		ReferEventFlagStatus(rmman.evf, &info);
		if (info.currPattern == RM_EV_EXIT) {
			SetEventFlag(rmman.evf, RM_EV_EXITED);
			ExitThread();
		}
		if (rmman.open) {
			rmman.rm.connected = rm_poll(&rmman.rm);
			rm_send(&rmman.rm);
		}
	}
}

/* Reads the last code from the receiver; 0 if the receiver does not answer. */
static int rm_poll(struct rm2_data *rm)
{
	u_char reply[SCMD_REPLY_SIZE];
	int i;

	if (sceCdApplySCmd(SCMD_RM_READ, NULL, 0, reply) == 0 || (reply[0] & SCMD_ERROR)) {
		rm->state = RM_STATE_DISCONN;
		return 0;
	}
	for (i = 0; i < RM_CODE_SIZE; i++) {
		rm->out[i] = reply[i + 1];
	}
	rm->state = RM_STATE_STABLE;
	return 1;
}

/* Sends the record to the EE, into the half of its buffer the frame number selects. */
static int rm_send(struct rm2_data *rm)
{
	struct rm2_ee_data *ee = &rm->ee;
	sceSifDmaData sdd;
	int oldstat = 0;
	int odd;
	u_int addr;
	int i;
	u_int id;

	odd = rm->frame & 1;
	ee->frame = rm->frame++;
	for (i = 0; i < RM_DATA_SIZE; i++) {
		ee->data[i] = rm->out[i];
	}
	ee->state = rm->state;
	ee->connected = rm->connected;
	sdd.data = (u_int)ee;
	addr = (u_int)rm->addr;
	if (odd) {
		addr += RM_EE_DMA_SIZE;
	}
	sdd.addr = addr;
	sdd.size = RM_EE_DMA_SIZE;    /* NOTE: bug: the transfer reads 16 bytes past rmman */
	sdd.mode = 0;
	CpuSuspendIntr(&oldstat);
	id = sceSifSetDma(&sdd, 1);
	CpuResumeIntr(oldstat);
	return id != 0;
}

/* Reads the IR feature byte of the receiver. */
int rm_get_irfeature(u_char *feature)
{
	u_char reply[SCMD_REPLY_SIZE];

	if (sceCdApplySCmd(SCMD_RM_IRFEATURE, NULL, 0, reply) == 0) {
		return 0;
	}
	if (reply[0] & SCMD_ERROR) {
		return 0;
	}
	*feature = reply[1];
	return 1;
}

/* Sends the receiver the IGNORE command; 0 if it fails. */
int rm_ignore(int mode)
{
	u_char reply[SCMD_REPLY_SIZE];

	reply[0] = mode;    /* NOTE: bug: the mode goes into the reply buffer and is never sent */
	if (sceCdApplySCmd(SCMD_RM_IGNORE, NULL, 0, reply) == 0 || (reply[0] & SCMD_ERROR)) {
		return 0;
	}
	return 1;
}

int rm_version(void)
{
	return Module.version;
}
