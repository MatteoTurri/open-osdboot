/*
 * RMMAN: the remote control, through a receiver plugged into a controller
 * port. A thread polls the receivers of the open ports at each vertical
 * blank, over SIO2, and sends what it got to a buffer of the EE.
 */

#include <kernel.h>
#include <sif.h>
#include <sio2man.h>
#include <vblank.h>
#include "rmman.h"

static char __ps2_libinfo__[16] = "PsIIrmman   2349";    /* unused, but part of the layout */

ModuleInfo Module = { "rmman", 0x0110 };

extern struct _iop_library _exp_rmman;

#define RM_MAX_PORT         2
#define RM_MAX_SLOT         4

/* the receiver's commands: its device number, then the command */
#define RM_DEVICE           0x61    /* its SIO address (pads 0x01, multitap 0x21, memory cards 0x81) */
#define RM_CMD_INIT         0x06    /* followed by the power mode */
#define RM_CMD_READ         0x04
#define RM_CMD_QUERY        0x0f    /* the reply's second byte is the mode */
#define RM_CMD_SIZE         7

/* the modes a receiver answers RM_CMD_QUERY with */
#define RM_MODE_READY       0x12    /* ready to be read */
#define RM_MODE_CONFIG      0x1f    /* waiting for RM_CMD_INIT */

/* the power modes sent when the port opens and when it closes */
#define RM_POWER_OPEN       0
#define RM_POWER_CLOSE      3

/* the tasks of an open port, in turn */
#define RM_TASK_QUERY       0
#define RM_TASK_INIT        1
#define RM_TASK_POLL        2

/* the frames between two queries for a receiver, and the failed commands after which the port
   looks for it again */
#define RM_RETRIES          10

/* event flag bits of a port */
#define EV_CLOSE            0x04    /* the port is asked to close */
#define EV_CLOSED           0x08    /* the thread has closed it */

struct rm_data {
	struct rm_ee_data ee;       /* the record, as sent */
	/* SBIOS uses the first byte as req_state. */
	int unused_30;              /* unused, but part of the layout */
	u_char in[RM_DATA_SIZE];    /* the command */
	u_char out[RM_DATA_SIZE];   /* the receiver's reply */
	int state;                  /* RM_STATE_* */
	int rstate;                 /* RM_RSTATE_* */
	u_int frame;                /* records sent */
	void *addr;                 /* the EE buffer */
	int port;
	int slot;                   /* unused, but part of the layout */
	int task;                   /* RM_TASK_* */
	int count;                  /* failed attempts */
	int power;                  /* the power mode of RM_CMD_INIT */
	int closed;                 /* the receiver took the power mode of the closing */
	int connected;
	int evf;                    /* EV_CLOSE, EV_CLOSED */
	int unused_a4;              /* unused, but part of the layout */
	sio2_transfer_data_t td;
};

static struct rm_data rm_ports[RM_MAX_PORT][RM_MAX_SLOT];
static int port_status[RM_MAX_PORT];   /* a bit for each open slot */

static struct {
	int evf;                    /* RM_EV_EXIT, RM_EV_EXITED */
	int thid;
	int init;                   /* rmmanInit done */
} rmman;

static void rm_thread(void);
static int rm_task(struct rm_data *rm);
static int rm_find(struct rm_data *rm);
static int rm_set_query_cmd(struct rm_data *rm);
static int rm_poll(struct rm_data *rm);
static int rm_set_read_cmd(struct rm_data *rm);
static int rm_execute(struct rm_data *rm);
static int rm_task_failed(struct rm_data *rm);
static int rm_send(struct rm_data *rm);
static int rm_init_remote(struct rm_data *rm);
static int rm_set_init_cmd(struct rm_data *rm);

int start(int argc, char *argv[])
{
	if (RegisterLibraryEntries(&_exp_rmman) != 0) {
		return NO_RESIDENT_END;
	}
	if (!rm_rpc_start()) {
		return NO_RESIDENT_END;
	}
	return RESIDENT_END;
}

int rmmanInit(void)
{
	struct EventFlagParam evf_param;
	struct ThreadParam thread_param;

	port_status[0] = 0;
	port_status[1] = 0;
	rmman.init = 1;
	evf_param.attr = EA_MULTI;
	evf_param.initPattern = 0;
	rmman.evf = CreateEventFlag(&evf_param);
	if (rmman.evf == 0) {    /* NOTE: bug: negative event and thread IDs pass these checks */
		return 0;
	}
	thread_param.attr = TH_C;
	thread_param.entry = rm_thread;
	thread_param.initPriority = RM_THREAD_PRIO;
	thread_param.stackSize = RM_STACK_SIZE;
	rmman.thid = CreateThread(&thread_param);
	if (rmman.thid == 0) {
		return 0;
	}
	StartThread(rmman.thid, 0);
	return 1;
}

int rmmanOpen(int port, int slot, void *addr, int *stat)
{
	struct EventFlagParam evf_param;
	int *ps = &port_status[port];
	struct rm_data *rm = &rm_ports[port][slot];

	*stat = 0;
	if ((*ps >> slot) & 1) {
		return 0;
	}
	rm->port = port;
	rm->slot = slot;
	rm->state = RM_STATE_EXECCMD;
	rm->rstate = RM_RSTATE_COMPLETE;
	rm->addr = addr;
	rm->task = RM_TASK_QUERY;
	rm->count = 0;
	evf_param.attr = EA_MULTI;
	evf_param.initPattern = 0;
	rm->evf = CreateEventFlag(&evf_param);  /* NOTE: bug: the event flag of the port is never deleted */
	if (rm->evf == 0) {    /* NOTE: bug: negative IDs pass this check */
		return 0;
	}
	rm->power = RM_POWER_OPEN;
	*ps |= 1 << slot;
	return 1;
}

int rmmanClose(int port, int slot)
{
	int *ps = &port_status[port];
	struct rm_data *rm = &rm_ports[port][slot];
	u_long res;

	if (!((*ps >> slot) & 1)) {
		return 0;
	}
	if (rm->state == RM_STATE_FINDRM) {
		*ps ^= 1 << slot;
	} else {
		SetEventFlag(rm->evf, EV_CLOSE);
		WaitEventFlag(rm->evf, EV_CLOSED, WEF_AND | WEF_CLEAR, &res);
		if (!rm->closed) {
			return 0;
		}
		*ps ^= 1 << slot;
	}
	return 1;
}

int rmmanEnd(void)
{
	u_long res;
	int *ps;
	int port;
	int slot;

	if (!rmman.init) {
		return 1;
	}
	for (port = 0; port < RM_MAX_PORT; port++) {
		ps = &port_status[port];
		for (slot = 0; slot < RM_MAX_SLOT; slot++) {
			if ((*ps >> slot) & 1) {
				rmmanClose(port, slot);
			}
		}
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
	struct rm_data *rm;
	int *ps;
	int port;
	int slot;

	for (;;) {
		WaitVblankStart();
		ReferEventFlagStatus(rmman.evf, &info);
		if (info.currPattern == RM_EV_EXIT) {
			SetEventFlag(rmman.evf, RM_EV_EXITED);
			ExitThread();
		}
		for (port = 0; port < RM_MAX_PORT; port++) {
			ps = &port_status[port];
			for (slot = 0; slot < RM_MAX_SLOT; slot++) {
				rm = &rm_ports[port][slot];
				if ((*ps >> slot) & 1) {
					ReferEventFlagStatus(rm->evf, &info);
					if (info.currPattern == EV_CLOSE) {
						rm->power = RM_POWER_CLOSE;
						if (rm_init_remote(rm)) {
							rm->closed = 1;
						} else {
							rm->closed = 0;
						}
						SetEventFlag(rm->evf, EV_CLOSED);
					} else {
						rm_task(rm);
					}
				}
			}
		}
	}
}

/* Carries out the task of the port, then sends the record to the EE. */
static int rm_task(struct rm_data *rm)
{
	switch (rm->task) {
	case RM_TASK_QUERY:
		if (rm->count == 0 && rm_find(rm)) {
			rm->count = 0;
			rm->state = RM_STATE_EXECCMD;
			rm->task++;
		} else if (rm->count >= RM_RETRIES) {
			rm->count = 0;
		} else {
			rm->count++;
			rm->state = RM_STATE_FINDRM;
		}
		break;
	case RM_TASK_INIT:
		if (rm_init_remote(rm)) {
			rm->count = 0;
			rm->task++;
		} else {
			rm_task_failed(rm);
		}
		break;
	case RM_TASK_POLL:
		rm->state = RM_STATE_STABLE;
		if (rm_poll(rm)) {
			rm->count = 0;
			if (rm->rstate == RM_RSTATE_BUSY) {    /* redundant as written */
				rm->rstate = RM_RSTATE_COMPLETE;
			}
		} else if (!rm_task_failed(rm) && rm->rstate == RM_RSTATE_BUSY) {
			rm->rstate = RM_RSTATE_FAILED;    /* redundant as written */
		}
		break;
	}
	rm_send(rm);
	return 1;
}

/* Looks for a receiver on the port, and sets it up if it waits for that. */
static int rm_find(struct rm_data *rm)
{
	rm_set_query_cmd(rm);
	if (!rm_execute(rm)) {
		return 0;
	}
	if (rm->port < RM_MAX_PORT) {
		switch (rm->out[1]) {
		case RM_MODE_READY:
			break;
		case RM_MODE_CONFIG:
			rm_init_remote(rm);
			break;
		default:
			rm->connected = 0;
			return 0;
		}
	}
	return 1;
}

/* Sets up the transfer for the port, with the query command. */
static int rm_set_query_cmd(struct rm_data *rm)
{
	int i;

	/* the timing of the port: ATT periods, baud divisors, acknowledge timeout, byte interval */
	rm->td.port_ctrl1[rm->port].f.att_low_per = 0x0f;
	rm->td.port_ctrl1[rm->port].f.att_min_high_per = SIO2_ATT_PERIOD;
	rm->td.port_ctrl1[rm->port].f.baud0_div = SIO2_BAUD0_DIV;
	rm->td.port_ctrl1[rm->port].f.baud1_div = SIO2_BAUD1_DIV;
	rm->td.port_ctrl2[rm->port].f.ack_timeout_per = SIO2_ACK_TIMEOUT;
	rm->td.port_ctrl2[rm->port].f.inter_byte_per = 0x06;
	rm->td.port_ctrl2[rm->port].f.mode = 1;
	rm->td.in = rm->in;
	rm->td.out = rm->out;
	rm->td.in_size = RM_CMD_SIZE;
	rm->in[0] = RM_DEVICE;
	rm->td.out_size = RM_CMD_SIZE;
	rm->td.regdata[1].word = 0;     /* one transfer */
	rm->in[1] = RM_CMD_QUERY;
	rm->td.regdata[0].f.port = rm->port;
	rm->td.regdata[0].f.type = SIO2_TR_NORMAL;
	rm->td.regdata[0].f.tx_size = RM_CMD_SIZE;
	rm->td.regdata[0].f.rx_size = RM_CMD_SIZE;
	for (i = 2; i < RM_CMD_SIZE; i++) {
		rm->in[i] = 0;
	}
	return 1;
}

static int rm_poll(struct rm_data *rm)
{
	rm_set_read_cmd(rm);
	return rm_execute(rm) != 0;
}

static int rm_set_read_cmd(struct rm_data *rm)
{
	int i;

	rm->in[0] = RM_DEVICE;
	rm->in[1] = RM_CMD_READ;
	for (i = 2; i < RM_CMD_SIZE; i++) {
		rm->in[i] = 0;
	}
	return 1;
}

/* Sends the command and reads the reply; 0 if no receiver answered. */
static int rm_execute(struct rm_data *rm)
{
	sio2_rm_transfer_init();
	sio2_transfer(&rm->td);
	sio2_transfer_reset();
	if (SIO2_STAT6C_ERR(rm->td.stat6c) != 0) {
		rm->connected = 0;
		return 0;
	}
	rm->connected = 1;
	return 1;
}

/* Counts a failed command; after RM_RETRIES of them the port looks for its receiver again and 0 is
   returned. */
static int rm_task_failed(struct rm_data *rm)
{
	if (++rm->count >= RM_RETRIES) {
		rm->task = RM_TASK_QUERY;
		return 0;
	}
	return rm->count;
}

/* Sends the record to the EE, into the half of its buffer the frame number selects. */
static int rm_send(struct rm_data *rm)
{
	struct rm_ee_data *ee = &rm->ee;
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
	sdd.size = RM_EE_DMA_SIZE;
	sdd.mode = 0;
	CpuSuspendIntr(&oldstat);
	id = sceSifSetDma(&sdd, 1);
	CpuResumeIntr(oldstat);
	return id != 0;
}

/* Sends the receiver the init command with the power mode of the port. */
static int rm_init_remote(struct rm_data *rm)
{
	rm_set_init_cmd(rm);
	return rm_execute(rm) != 0;
}

static int rm_set_init_cmd(struct rm_data *rm)
{
	int i;

	rm->in[0] = RM_DEVICE;
	rm->in[1] = RM_CMD_INIT;
	rm->in[2] = rm->power;
	for (i = 3; i < RM_CMD_SIZE; i++) {
		rm->in[i] = 0;
	}
	return 1;
}

int rm_version(void)
{
	return Module.version;
}
