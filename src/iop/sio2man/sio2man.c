/*
 * SIO2MAN: the manager of SIO2, the serial interface of the controller and
 * memory card ports. A client takes SIO2 for its device, queues transfers
 * through sio2_transfer() and gives it back with sio2_transfer_reset(); one
 * thread runs the transfers so that only one client uses SIO2 at a time.
 */

#include <kernel.h>
#include <stdio.h>
#include <sysclib.h>
#include <ctype.h>
#include <dmacman.h>
#include <sio2man.h>

static char __ps2_libinfo__[16] = "PsIIsio2man 2300";    /* unused, but part of the layout */

ModuleInfo Module = { "sio2man", 0x0204 };

extern struct _iop_library _exp_sio2man;

/* the registers of SIO2 */
#define SIO2_REG_BASE       0xbf808200
#define SIO2_REG(off)       (*(volatile u_int *)(SIO2_REG_BASE + (off)))
/* the data FIFOs, a byte wide */
#define SIO2_REG8(off)      (*(u_char *)(SIO2_REG_BASE + (off)))

#define SIO2_REGN(n)        SIO2_REG((n) << 2)              /* the queue, 16 words */
#define SIO2_PORT_CTRL1(n)  SIO2_REG(0x40 + ((n) << 3))
#define SIO2_PORT_CTRL2(n)  SIO2_REG(0x44 + ((n) << 3))
#define SIO2_DATA_OUT       SIO2_REG8(0x60)
#define SIO2_DATA_IN        SIO2_REG8(0x64)
#define SIO2_CTRL           SIO2_REG(0x68)
#define SIO2_STAT6C         SIO2_REG(0x6c)
#define SIO2_STAT70         SIO2_REG(0x70)
#define SIO2_STAT74         SIO2_REG(0x74)
#define SIO2_UNKN78         SIO2_REG(0x78)
#define SIO2_UNKN7C         SIO2_REG(0x7c)
#define SIO2_STAT           SIO2_REG(0x80)    /* the interrupt status, cleared by writing it back */

/* SIO2_CTRL */
#define SIO2_CTRL_START     0x01        /* run the queue */
#define SIO2_CTRL_RESET     0x0c        /* clear the queue and the buffers */
#define SIO2_CTRL_INIT      0x3bc

/* the event flag between the clients and the thread */
#define EF_PAD_TRANSFER_INIT        0x0001
#define EF_PAD_TRANSFER_READY       0x0002
#define EF_MC_TRANSFER_INIT         0x0004
#define EF_MC_TRANSFER_READY        0x0008
#define EF_MTAP_TRANSFER_INIT       0x0010
#define EF_MTAP_TRANSFER_READY      0x0020
#define EF_RM_TRANSFER_INIT         0x0040
#define EF_RM_TRANSFER_READY        0x0080
#define EF_IMODE_TRANSFER_INIT      0x0100
#define EF_IMODE_TRANSFER_READY     0x0200
#define EF_TRANSFER_START           0x0400
#define EF_TRANSFER_FINISH          0x0800
#define EF_TRANSFER_RESET           0x1000
#define EF_SIO2_INTR_COMPLETE       0x2000      /* the queue has run */

#define EF_ANY_TRANSFER_INIT        (EF_PAD_TRANSFER_INIT | EF_MC_TRANSFER_INIT | EF_MTAP_TRANSFER_INIT | \
                                     EF_RM_TRANSFER_INIT | EF_IMODE_TRANSFER_INIT)

#define SIO2_DMA_PRIORITY   3

#define THPRI_ARG           "thpri="
#define THREAD_PRIORITY     16
#define THREAD_STACK_SIZE   0x2000

struct sio2_data {
	int unused_00;                      /* unused, but part of the layout */
	int evfid;
	int thid;
	int thpri;
	sio2_transfer_data_t *td;           /* the transfer sio2_transfer() hands over */
	sio2_mtap_change_slot_t mtap_change_slot;
	sio2_mtap_get_slot_max_t mtap_get_slot_max;
	sio2_mtap_get_slot_max_t mtap_get_slot_max2;
	sio2_mtap_update_slots_t mtap_update_slots;
};

static int sio2_inited = 0;
static struct sio2_data sio2_data;

/* debug output requires the vfdprintf import, absent from this build */
static void dprintf(const char *fmt, ...)
{
#ifdef SIO2MAN_DEBUG
	va_list ap;

	va_start(ap, fmt);
	vfdprintf(1, fmt, ap);
	va_end(ap);
#endif
}

void sio2_ctrl_set(u_int val)
{
	SIO2_CTRL = val;
}

u_int sio2_ctrl_get(void)
{
	return SIO2_CTRL;
}

u_int sio2_stat6c_get(void)
{
	return SIO2_STAT6C;
}

void sio2_portN_ctrl1_set(int port, u_int val)
{
	SIO2_PORT_CTRL1(port) = val;
}

u_int sio2_portN_ctrl1_get(int port)
{
	return SIO2_PORT_CTRL1(port);
}

void sio2_portN_ctrl2_set(int port, u_int val)
{
	SIO2_PORT_CTRL2(port) = val;
}

u_int sio2_portN_ctrl2_get(int port)
{
	return SIO2_PORT_CTRL2(port);
}

u_int sio2_stat70_get(void)
{
	return SIO2_STAT70;
}

void sio2_regN_set(int n, u_int val)
{
	SIO2_REGN(n) = val;
}

u_int sio2_regN_get(int n)
{
	return SIO2_REGN(n);
}

u_int sio2_stat74_get(void)
{
	return SIO2_STAT74;
}

void sio2_unkn78_set(u_int val)
{
	SIO2_UNKN78 = val;
}

u_int sio2_unkn78_get(void)
{
	return SIO2_UNKN78;
}

void sio2_unkn7c_set(u_int val)
{
	SIO2_UNKN7C = val;
}

u_int sio2_unkn7c_get(void)
{
	return SIO2_UNKN7C;
}

void sio2_data_out(u_char val)
{
	SIO2_DATA_OUT = val;
}

u_char sio2_data_in(void)
{
	return SIO2_DATA_IN;
}

void sio2_stat_set(u_int val)
{
	SIO2_STAT = val;
}

u_int sio2_stat_get(void)
{
	return SIO2_STAT;
}

static void sio2_init(void)
{
	sio2_ctrl_set(SIO2_CTRL_INIT);
}

static void sio2_reset(void)
{
	sio2_ctrl_set(sio2_ctrl_get() | SIO2_CTRL_RESET);
}

/* Loads the queue, the port settings and the data to send of td. */
static void send_td(sio2_transfer_data_t *td)
{
	int i;

	for (i = 0; i < SIO2_NPORTS; i++) {
		sio2_portN_ctrl1_set(i, td->port_ctrl1[i].word);
		sio2_portN_ctrl2_set(i, td->port_ctrl2[i].word);
	}
	for (i = 0; i < SIO2_NREGS; i++) {
		sio2_regN_set(i, td->regdata[i].word);
	}
	for (i = 0; i < td->in_size; i++) {
		sio2_data_out(td->in[i]);
	}
	if (td->in_dma.addr) {
		sceSetSliceDMA(IOP_DMAC_SIO2in, td->in_dma.addr, td->in_dma.size, td->in_dma.count, DMAC_FROM_MEM);
		sceStartDMA(IOP_DMAC_SIO2in);
	}
	if (td->out_dma.addr) {
		sceSetSliceDMA(IOP_DMAC_SIO2out, td->out_dma.addr, td->out_dma.size, td->out_dma.count, DMAC_TO_MEM);
		sceStartDMA(IOP_DMAC_SIO2out);
	}
}

static void sio2_start(void)
{
	sio2_ctrl_set(sio2_ctrl_get() | SIO2_CTRL_START);
}

/* Stores the state SIO2 ended in and the data received in td. */
static void recv_td(sio2_transfer_data_t *td)
{
	int i;

	td->stat6c = sio2_stat6c_get();
	td->stat70 = sio2_stat70_get();
	td->stat74 = sio2_stat74_get();
	for (i = 0; i < td->out_size; i++) {
		td->out[i] = sio2_data_in();
	}
}

#define SIO2_GRANT(request, ready) { \
	ClearEventFlag(sio2_data.evfid, ~(request)); \
	SetEventFlag(sio2_data.evfid, (ready)); \
}

/*
 * Grants SIO2 to one client at a time, then runs its transfers until it gives
 * SIO2 back.
 */
static void sio2_basic_thread(void *arg)
{
	u_long bits;

	for (;;) {
		WaitEventFlag(sio2_data.evfid, EF_ANY_TRANSFER_INIT, WEF_OR, &bits);
		if (bits & EF_PAD_TRANSFER_INIT) {
			SIO2_GRANT(EF_PAD_TRANSFER_INIT, EF_PAD_TRANSFER_READY);
		} else if (bits & EF_RM_TRANSFER_INIT) {
			SIO2_GRANT(EF_RM_TRANSFER_INIT, EF_RM_TRANSFER_READY);
		} else if (bits & EF_IMODE_TRANSFER_INIT) {
			SIO2_GRANT(EF_IMODE_TRANSFER_INIT, EF_IMODE_TRANSFER_READY);
		} else if (bits & EF_MC_TRANSFER_INIT) {
			SIO2_GRANT(EF_MC_TRANSFER_INIT, EF_MC_TRANSFER_READY);
		} else if (bits & EF_MTAP_TRANSFER_INIT) {
			SIO2_GRANT(EF_MTAP_TRANSFER_INIT, EF_MTAP_TRANSFER_READY);
		} else {
			dprintf("SIO2_BASIC_THREAD : why I wakeup ? %08lx\n", bits);
			return;
		}

		for (;;) {
			WaitEventFlag(sio2_data.evfid, EF_TRANSFER_START | EF_TRANSFER_RESET, WEF_OR, &bits);
			if (bits & EF_TRANSFER_RESET) {
				ClearEventFlag(sio2_data.evfid, ~EF_TRANSFER_RESET);
				break;
			}
			ClearEventFlag(sio2_data.evfid, ~EF_TRANSFER_START);
			sio2_reset();
			send_td(sio2_data.td);
			sio2_start();
			WaitEventFlag(sio2_data.evfid, EF_SIO2_INTR_COMPLETE, WEF_AND, NULL);
			ClearEventFlag(sio2_data.evfid, ~EF_SIO2_INTR_COMPLETE);
			recv_td(sio2_data.td);
			SetEventFlag(sio2_data.evfid, EF_TRANSFER_FINISH);
		}
	}
}

static int sio2_intr_handler(void *arg)
{
	struct sio2_data *sd = arg;

	sio2_stat_set(sio2_stat_get());
	iSetEventFlag(sd->evfid, EF_SIO2_INTR_COMPLETE);
	return 1;
}

static int create_event_flag(void)
{
	struct EventFlagParam efp;

	efp.attr = EA_MULTI;
	efp.initPattern = 0;
	return CreateEventFlag(&efp);
}

static int create_main_thread(void)
{
	struct ThreadParam param;

	param.attr = TH_C;
	param.entry = sio2_basic_thread;
	param.stackSize = THREAD_STACK_SIZE;
	param.initPriority = sio2_data.thpri;
	return CreateThread(&param);
}

/* The argument thpri=<n> sets the priority of the thread. */
int start(int argc, char *argv[])
{
	int i;
	int pri;
	char *p;
	int state;

	if (RegisterLibraryEntries(&_exp_sio2man) != 0) {
		return NO_RESIDENT_END;
	}
	if (sio2_inited) {
		return NO_RESIDENT_END;
	}
	sio2_inited = 1;

	sio2_data.thpri = THREAD_PRIORITY;
	for (i = 1; i < argc; i++) {
		if (strncmp(THPRI_ARG, argv[i], sizeof(THPRI_ARG) - 1) == 0) {
			p = argv[i] + (sizeof(THPRI_ARG) - 1);
			pri = -1;
			if (isdigit(*p)) {
				pri = strtol(p, NULL, 10);
			}
			if (pri < USER_HIGHEST_PRIORITY || pri > USER_LOWEST_PRIORITY) {
				printf("SIO2MAN:invalid priority_main %d\n", pri);
				return NO_RESIDENT_END;
			}
			sio2_data.thpri = pri;
		}
	}

	sio2_data.mtap_change_slot = NULL;
	sio2_data.mtap_get_slot_max = NULL;
	sio2_data.mtap_get_slot_max2 = NULL;
	sio2_data.mtap_update_slots = NULL;
	sio2_init();
	sio2_data.evfid = create_event_flag(); /* NOTE: bug: startup ignores event flag and thread creation errors */
	sio2_data.thid = create_main_thread();

	CpuSuspendIntr(&state);
	RegisterIntrHandler(INUM_SIO2, HTYPE_C, sio2_intr_handler, &sio2_data);
	EnableIntr(INUM_SIO2);
	CpuResumeIntr(state);

	sceSetDMAPriority(IOP_DMAC_SIO2in, SIO2_DMA_PRIORITY);
	sceSetDMAPriority(IOP_DMAC_SIO2out, SIO2_DMA_PRIORITY);
	sceEnableDMAChannel(IOP_DMAC_SIO2in);
	sceEnableDMAChannel(IOP_DMAC_SIO2out);

	StartThread(sio2_data.thid, 0);
	return RESIDENT_END;
}

void shutdown(void)
{
	int thid;
	int state;

	thid = GetThreadId(); /* redundant as written */
	CpuSuspendIntr(&state);
	DisableIntr(INUM_SIO2, NULL);
	ReleaseIntrHandler(INUM_SIO2);
	CpuResumeIntr(state);
	sceDisableDMAChannel(IOP_DMAC_SIO2in);
	sceDisableDMAChannel(IOP_DMAC_SIO2out);
}

#define SIO2_REQUEST(request, reply) { \
	SetEventFlag(sio2_data.evfid, (request)); \
	WaitEventFlag(sio2_data.evfid, (reply), WEF_AND, NULL); \
	ClearEventFlag(sio2_data.evfid, ~(reply)); \
}

void sio2_pad_transfer_init(void)
{
	SIO2_REQUEST(EF_PAD_TRANSFER_INIT, EF_PAD_TRANSFER_READY);
}

void sio2_mc_transfer_init(void)
{
	SIO2_REQUEST(EF_MC_TRANSFER_INIT, EF_MC_TRANSFER_READY);
}

void sio2_mtap_transfer_init(void)
{
	SIO2_REQUEST(EF_MTAP_TRANSFER_INIT, EF_MTAP_TRANSFER_READY);
}

void sio2_rm_transfer_init(void)
{
	SIO2_REQUEST(EF_RM_TRANSFER_INIT, EF_RM_TRANSFER_READY);
}

void sio2_imode_transfer_init(void)
{
	SIO2_REQUEST(EF_IMODE_TRANSFER_INIT, EF_IMODE_TRANSFER_READY);
}

/* Runs the transfers of td and waits for their end. */
int sio2_transfer(sio2_transfer_data_t *td)
{
	sio2_data.td = td;
	SIO2_REQUEST(EF_TRANSFER_START, EF_TRANSFER_FINISH);
	return 1;
}

void sio2_transfer_reset(void)
{
	SetEventFlag(sio2_data.evfid, EF_TRANSFER_RESET);
}

void sio2_mtap_change_slot_set(sio2_mtap_change_slot_t func)
{
	sio2_data.mtap_change_slot = func;
}

void sio2_mtap_get_slot_max_set(sio2_mtap_get_slot_max_t func)
{
	sio2_data.mtap_get_slot_max = func;
}

void sio2_mtap_get_slot_max2_set(sio2_mtap_get_slot_max_t func)
{
	sio2_data.mtap_get_slot_max2 = func;
}

void sio2_mtap_update_slots_set(sio2_mtap_update_slots_t func)
{
	sio2_data.mtap_update_slots = func;
}

/*
 * slots[0..3] is the slot wanted on each port, -1 for no change; slots[4..7]
 * gets 1 where that worked. Nonzero if it worked on every port.
 */
int sio2_mtap_change_slot(int *slots)
{
	int i;
	int ret;

	if (sio2_data.mtap_change_slot) {
		ret = sio2_data.mtap_change_slot(slots);
	} else {
		ret = 1;
		for (i = 0; i < SIO2_NPORTS; i++) {
			if (slots[i] == -1 || slots[i] == 0) {
				slots[i + SIO2_NPORTS] = 1;
			} else {
				slots[i + SIO2_NPORTS] = 0;
				ret = 0;
			}
		}
	}
	return ret;
}

int sio2_mtap_get_slot_max(int port)
{
	if (sio2_data.mtap_get_slot_max) {
		return sio2_data.mtap_get_slot_max(port);
	}
	return 1;
}

int sio2_mtap_get_slot_max2(int port)
{
	if (sio2_data.mtap_get_slot_max2) {
		return sio2_data.mtap_get_slot_max2(port);
	}
	return 1;
}

void sio2_mtap_update_slots(void)
{
	if (sio2_data.mtap_update_slots) {
		sio2_data.mtap_update_slots();
	}
}
