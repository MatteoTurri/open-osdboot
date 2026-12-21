/*
 * PADMAN: the controllers of the two ports and of the slots of a
 * multitap. The threads of each opened slot talk to its controller, the
 * main thread runs them once a frame and sends what they read to the EE.
 */

#include <kernel.h>
#include <sysmem.h>
#include <stdio.h>
#include <sysclib.h>
#include <ctype.h>
#include <sif.h>
#include <vblank.h>
#include <sio2man.h>
#include "padman.h"
#include "paddata.h"
#include "sio2cmds.h"

static char __ps2_libinfo__[16] = "PsIIpadman  2300";    /* unused, but part of the layout */

ModuleInfo Module = { "padman", 0x0402 };

extern struct _iop_library _exp_padman;

static volatile u_int *const sb_stat = (volatile u_int *)0xbd000040;

#ifdef PADMAN_DEBUG
#define DPRINTF(args)   printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

/* what a slot is doing */
#define TASK_NONE               0
#define TASK_UPDATE_PAD         1
#define TASK_QUERY_PAD          2
#define TASK_PORT_CLOSE         3
#define TASK_SET_MAIN_MODE      4
#define TASK_SET_ACT_ALIGN      5
#define TASK_SET_BUTTON_INFO    6
#define TASK_SET_VREF_PARAM     7

/* the default priorities of the threads, which the argument thpri=high,low changes */
#define PADMAN_THPRI_HI         20
#define PADMAN_THPRI_LO         46

/* the terms of padInfoMode and padInfoAct, as in the EE's libpad */
#define InfoModeCurID           1
#define InfoModeCurExID         2
#define InfoModeCurExOffs       3
#define InfoModeIdTable         4

#define InfoActFunc             1
#define InfoActSub              2
#define InfoActSize             3
#define InfoActCurr             4

/* the current all the motors of the controllers may draw together, as InfoActCurr counts it */
#define ACT_CURRENT_MAX         60

#define PAD_RETRIES 10
#define PAD_ACT_BYTES 6
#define PAD_ACT_UNUSED 0xff
#define PAD_VREF_COUNT 12
#define PAD_POLL_STACK 0x600
#define PAD_COMMAND_STACK 0x400

/* the state of a slot */
#define PAD_STATE_DISCONN       0
#define PAD_STATE_FINDPAD       1
#define PAD_STATE_FINDCTP1      2
#define PAD_STATE_EXECCMD       5
#define PAD_STATE_STABLE        6
#define PAD_STATE_ERROR         7

/* what is known of the modes of a controller */
#define MODE_CONFIG_NO_PAD      0
#define MODE_CONFIG_QUERY_PAD   1
#define MODE_CONFIG_READY       2

/* the state of the last request on a slot */
#define PAD_RSTAT_COMPLETE      0
#define PAD_RSTAT_FAILED        1
#define PAD_RSTAT_BUSY          2

/* the event flag of a slot */
#define EF_UPDATE_PAD           0x0001
#define EF_QUERY_PAD            0x0002
#define EF_SET_MAIN_MODE        0x0008
#define EF_SET_ACT_ALIGN        0x0010
#define EF_SET_BUTTON_INFO      0x0020
#define EF_SET_VREF_PARAM       0x0040
#define EF_PAD_TRANSFER_START   0x0080
#define EF_PAD_TRANSFER_DONE    0x0100
#define EF_TASK_DONE            0x0200
#define EF_PORT_CLOSE           0x0400
#define EF_EXIT_THREAD          0x1000

/* the event flag of the vblank handlers */
#define EF_VB_TRANSFER          0x0001
#define EF_VB_TRANSFER_DONE     0x0004
#define EF_VB_WAIT_THREAD_EXIT  0x0008

/* the state of the module, which the vertical blank handlers share */
typedef struct {
	volatile int padEnd;        /* padEnd waits for the two threads to exit */
	volatile int eventflag;
	volatile int init;
	volatile int stopTransfer;  /* 0 once the main thread is ready for the next frame's transfers */
	int mainTid;
	int transferTid;
	int unused_18; /* unused, but part of the layout */
	int padman_init;
	void *pad_area;
	int thpri_hi;
	int thpri_lo;
} vblankData_t;

/* what the EE reads of a slot, sent every frame */
typedef struct {
	u_char data[PAD_BUFFER_SIZE];
	u_int actDirData[2];
	u_int actAlignData[2];
	u_int actData[4];
	u_int combData[4];
	u_int modeTable[2];
	u_int frame;
	u_int findPadRetries;
	u_int length;
	u_char modeConfig;
	u_char modeCurId;
	u_char model;
	u_char buttonDataReady;
	u_char nrOfModes;
	u_char modeCurOffs;
	u_char nrOfActuators;
	u_char numActComb;
	u_char buttonInfoSet;
	u_char mode;
	u_char lock;
	u_char actDirSize;
	u_char state;
	u_char reqState;
	u_char currentTask;
	u_char runTask;
	u_char stat70bit;
	u_char buttonInfo[4];
	u_char buttonMask[4];
	u_char padding[3];
} ee_paddata_t;

/* the actuator settings the EE writes, in turn into the one or the other */
typedef struct {
	u_int count;
	u_int valid;
	u_int size; /* written by the EE, ignored here */
	u_char data[20];
} ee_actdirect_t;

typedef struct {
	ee_paddata_t ee_pdata;
	ee_actdirect_t ee_actDirect[2];
	u_char modeConfig;
	u_char modeCurId;
	u_char model;
	u_char numModes;
	u_char modeCurOffs;
	u_char numActuators;
	u_char numActComb;
	u_char disconnected;
	u_char actData[4][4];
	u_char combData[4][4];
	u_short modeTable[4];
	u_char buttonInfo[4];
	u_char buttonMask[4];
	u_char modeParam[PAD_VREF_COUNT];
	u_short unused_104; /* unused, but part of the layout */
	u_short buttonInfoSet;      /* padSetButtonInfo has gone through */
	u_char inbuffer[PAD_BUFFER_SIZE];
	u_char outbuffer[PAD_BUFFER_SIZE];
	u_char buttonStatus[PAD_BUFFER_SIZE];
	u_short buttonDataReady;
	u_char mode;
	u_char lock;
	u_char actDirectData[8];
	u_short actDirectSize;
	u_char actAlignData[PAD_ACT_BYTES];     /* the motor each byte of the direct data drives, 0xff for none */
	u_short state;              /* PAD_STATE_* */
	u_short reqState;           /* PAD_RSTAT_* */
	u_int frame;
	u_int padarea_ee_addr;
	u_int findPadRetries;
	int updatepadTid;
	int querypadTid;
	int unused_194; /* unused, but part of the layout */
	int setmainmodeTid;
	int setactalignTid;
	int setbuttoninfoTid;
	int setvrefparamTid;
	int eventflag;
	short port;
	short slot;
	u_int currentTask;          /* TASK_*, what the slot's threads are doing */
	u_int runTask;              /* the request to start in the next frame */
	int taskTid;                /* the thread that carries out runTask */
	u_int stat70bit;
	u_int unused_1c0; /* unused, but part of the layout */
	int closeWait;
} padState_t;

static int padman_warning = 1;
static volatile int vblank_end = 0;    /* unused, but part of the layout */
static int frame_count = 0;
static int sifdma_id = 0;
static u_int vblank_count = 0;
static int mainThreadCount = 0;

static padState_t padState[PAD_NPORTS][PAD_NSLOTS];
static int openSlots[PAD_NPORTS];       /* a bit for each open slot of a port */
static vblankData_t vblankData;
static sceSifDmaData sifdma_td[16];

static int VblankEnd(void *arg)
{
	vblank_end = 1;
	return 1;
}

/* Takes the motor settings of the EE's last write, if it has not been taken yet. */
static int UpdateActDirect(padState_t *pstate)
{
	u_int newer;
	ee_actdirect_t *act;

	newer = pstate->ee_actDirect[0].count < pstate->ee_actDirect[1].count;
	act = &pstate->ee_actDirect[newer];
	if (act->valid != 0) {
		padSetActDirect(pstate->port, pstate->slot, act->data);
		act->valid = 0;
	}
	return newer;
}

/*
 * Waits for any of the bits and clears them; ends the thread instead when the
 * slot or the module is closed. mode and resbits_out are not used.
 */
static void WaitClearEvent(int eventflag, u_int bits, int mode, u_long *resbits_out)
{
	u_long resbits;
	struct ThreadInfo info;

	WaitEventFlag(eventflag, bits | EF_EXIT_THREAD, WEF_OR, &resbits);
	if (resbits & EF_EXIT_THREAD) {
		ReferThreadStatus(0, &info);
		SetEventFlag(eventflag, EF_EXIT_THREAD);
		ExitThread();
	}
	ClearEventFlag(eventflag, ~bits);
}

/* Counts the main and transfer threads that have not exited, from an interrupt handler. */
static int VbReferThreadStatus(vblankData_t *vData)
{
	struct ThreadInfo info;
	int ret = 0;

	if (iReferThreadStatus(vData->mainTid, &info) == 0) {
		if ((info.status & THS_DORMANT) == 0)
			ret++;
	}
	if (iReferThreadStatus(vData->transferTid, &info) == 0) {
		if ((info.status & THS_DORMANT) == 0)
			ret++;
	}
	return ret;
}

static void DeleteThreadsEventFlag(vblankData_t *vData)
{
	DeleteThread(vData->mainTid);
	DeleteThread(vData->transferTid);
	DeleteEventFlag(vData->eventflag);
}

/* Returns 1 when all the threads of a slot have exited. */
static int GetThreadsStatus(padState_t *pstate)
{
	struct ThreadInfo info;
	int count = 0;

	if (ReferThreadStatus(pstate->updatepadTid, &info) == 0) {
		if ((info.status & THS_DORMANT) == 0)
			count++;
	}
	if (ReferThreadStatus(pstate->querypadTid, &info) == 0) {
		if ((info.status & THS_DORMANT) == 0)
			count++;
	}
	if (ReferThreadStatus(pstate->setmainmodeTid, &info) == 0) {
		if ((info.status & THS_DORMANT) == 0)
			count++;
	}
	if (ReferThreadStatus(pstate->setactalignTid, &info) == 0) {
		if ((info.status & THS_DORMANT) == 0)
			count++;
	}
	if (ReferThreadStatus(pstate->setbuttoninfoTid, &info) == 0) {
		if ((info.status & THS_DORMANT) == 0)
			count++;
	}
	if (ReferThreadStatus(pstate->setvrefparamTid, &info) == 0) {
		if ((info.status & THS_DORMANT) == 0)
			count++;
	}
	return count < 1;
}

static void DeleteThreads(padState_t *pstate)
{
	DeleteThread(pstate->updatepadTid);
	DeleteThread(pstate->querypadTid);
	DeleteThread(pstate->setmainmodeTid);
	DeleteThread(pstate->setactalignTid);
	DeleteThread(pstate->setbuttoninfoTid);
	DeleteThread(pstate->setvrefparamTid);
}

/*
 * Sends the state of each open slot to its pad area on the EE, into one
 * frame buffer or the other by the parity of the frame; nothing while the
 * last DMA transfer is still running.
 */
static void DmaSendEE(void)
{
	int dma_stat;
	int intr_state = 0;
	int port, slot;
	int *slots;
	int count = 0;
	int id;

	dma_stat = sceSifDmaStat(sifdma_id);
	if (dma_stat >= 0) {
		if (frame_count % 240 == 0 && padman_warning) {
			Kprintf("padman: DMA Busy ID = %08x ret = %d\n", sifdma_id, dma_stat);
			Kprintf("        SB_STAT = %08x\n", *sb_stat);
		}
		return;
	}
	for (port = 0; port < PAD_NPORTS; port++) {
		for (slot = 0; slot < PAD_NSLOTS; slot++) {
			slots = &openSlots[port];
			if ((*slots >> slot) & 1) {
				padState_t *p = &padState[port][slot];
				ee_paddata_t *pdata = &p->ee_pdata;
				int bank;

				bank = p->frame & 1;
				pdata->frame = p->frame++;
				pdata->findPadRetries = p->findPadRetries;
				pdata->modeConfig = p->modeConfig;
				pdata->modeCurId = p->modeCurId;
				pdata->model = p->model;
				pdata->buttonDataReady = p->buttonDataReady;
				pdata->nrOfModes = p->numModes;
				pdata->modeCurOffs = p->modeCurOffs;
				pdata->nrOfActuators = p->numActuators;
				pdata->numActComb = p->numActComb;
				pdata->buttonInfoSet = p->buttonInfoSet;
				pdata->mode = p->mode;
				pdata->lock = p->lock;
				pdata->actDirSize = p->actDirectSize;
				pdata->state = p->state;
				pdata->reqState = p->reqState;
				pdata->currentTask = p->currentTask;
				pdata->runTask = p->runTask;
				memcpy(pdata->actDirData, p->actDirectData, sizeof(pdata->actDirData));
				memcpy(pdata->actAlignData, p->actAlignData,
				    sizeof(pdata->actAlignData)); /* NOTE: bug: also copies state */
				memcpy(pdata->actData, p->actData, sizeof(pdata->actData));
				memcpy(pdata->combData, p->combData, sizeof(pdata->combData));
				memcpy(pdata->modeTable, p->modeTable, sizeof(pdata->modeTable));
				memcpy(pdata->buttonMask, p->buttonMask, sizeof(pdata->buttonMask));
				memcpy(pdata->buttonInfo, p->buttonInfo, sizeof(pdata->buttonInfo));
				pdata->stat70bit = p->stat70bit;
				if (p->buttonDataReady == 1)
					pdata->length = padSetupEEButtonData(port, slot, pdata->data);
				else
					pdata->length = 0;
				sifdma_td[count].addr = p->padarea_ee_addr;
				if (bank)
					sifdma_td[count].addr += sizeof(ee_paddata_t);
				sifdma_td[count].data = (u_int)pdata;
				sifdma_td[count].size = sizeof(ee_paddata_t);
				sifdma_td[count].mode = 0;
				count++;
			}
		}
	}
	if (count != 0) {
		CpuSuspendIntr(&intr_state);
		id = sceSifSetDma(sifdma_td, count);
		CpuResumeIntr(intr_state);
		sifdma_id = id;
		if (id == 0 && padman_warning)
			Kprintf("padman: sceSifSetDma faild\n");
	}
}

/* Moves an answer one byte later, behind 0xff: on a port whose stat70 bit is set it comes one byte early. */
static void shiftarray(u_char *buf)
{
	u_char temp[PAD_BUFFER_SIZE];
	int i;

	for (i = 0; i < PAD_BUFFER_SIZE; i++)
		temp[i] = buf[i];
	buf[0] = 0xff;
	for (i = 1; i < PAD_BUFFER_SIZE; i++)
		buf[i] = temp[i - 1];
}

/* Starts the frame's transfers if the main thread is ready for them; tells padEnd once the threads have exited. */
static int VblankStart(void *arg)
{
	vblankData_t *vData = arg;

	vblank_end = 0;
	frame_count++;
	vblank_count++;
	if (vData->init == 1) {
		if (vData->stopTransfer == 0) {
			vData->stopTransfer = 1;
			iSetEventFlag(vData->eventflag, EF_VB_TRANSFER);
		} else if (vblank_count >= 60) {
			if (padman_warning)
				Kprintf("padman: *** VBLANK OVERLAP ***\n");
			vblank_count = 0;
		}
	}
	if (vData->padEnd == 1) {
		if (VbReferThreadStatus(vData) == 0)
			iSetEventFlag(vData->eventflag, EF_VB_WAIT_THREAD_EXIT);
	}
	return 1;
}

static void TransferThread(void)
{
	while (1) {
		WaitClearEvent(vblankData.eventflag, EF_VB_TRANSFER, WEF_AND | WEF_CLEAR, NULL);
		pdTransfer();
		SetEventFlag(vblankData.eventflag, EF_VB_TRANSFER_DONE);
	}
}

/*
 * Once a frame: starts the request waiting on each open slot and has the
 * slot's thread set up its transfer, lets the transfer thread run them all,
 * hands the answers back to the slots' threads and sends the result to the EE.
 */
static void MainThread(void)
{
	int port, slot;
	padState_t *p;
	int *slots;

	while (1) {
		mainThreadCount++;
		if (mainThreadCount % 30 == 0)
			sio2_mtap_update_slots();
		for (port = 0; port < PAD_NPORTS; port++) {
			slots = &openSlots[port];
			for (slot = 0; slot < PAD_NSLOTS; slot++) {
				pdSetActive(port, slot, 0);
				if ((*slots >> slot) & 1) {
					p = &padState[port][slot];
					p->stat70bit = pdGetStat70bit(port, slot);
					if (p->runTask != TASK_NONE) {
						if (p->runTask == TASK_PORT_CLOSE) {
							p->currentTask = p->runTask;
							p->runTask = TASK_NONE;
							p->reqState = PAD_RSTAT_BUSY;
							SetEventFlag(p->eventflag, EF_EXIT_THREAD);
						} else if (p->currentTask == TASK_UPDATE_PAD) {
							StartThread(p->taskTid, 0);
							p->currentTask = p->runTask;
							p->runTask = TASK_NONE;
							p->reqState = PAD_RSTAT_BUSY;
						} else {
							p->runTask = TASK_NONE;
							p->reqState = PAD_RSTAT_FAILED;
						}
					}
					switch (p->currentTask) {
					case TASK_UPDATE_PAD:
						SetEventFlag(p->eventflag, EF_UPDATE_PAD);
						WaitEventFlag(p->eventflag, EF_PAD_TRANSFER_START, WEF_CLEAR, NULL);
						pdSetActive(port, slot, 1);
						break;
					case TASK_QUERY_PAD:
						p->buttonDataReady = 0;
						SetEventFlag(p->eventflag, EF_QUERY_PAD);
						WaitEventFlag(p->eventflag, EF_PAD_TRANSFER_START, WEF_CLEAR, NULL);
						pdSetActive(port, slot, 1);
						break;
					case TASK_PORT_CLOSE:
						p->buttonDataReady = 0;
						if (GetThreadsStatus(p) == 1) {
							p->currentTask = TASK_NONE;
							p->reqState = PAD_RSTAT_COMPLETE;
							*slots ^= 1 << slot;
							DeleteThreads(p);
							if (p->closeWait != 0) {
								SetEventFlag(p->eventflag, EF_PORT_CLOSE);
							} else {
								DeleteEventFlag(p->eventflag);
								p->eventflag = 0;
							}
						}
						break;
					case TASK_SET_MAIN_MODE:
						p->buttonDataReady = 0;
						SetEventFlag(p->eventflag, EF_SET_MAIN_MODE);
						WaitEventFlag(p->eventflag, EF_PAD_TRANSFER_START, WEF_CLEAR, NULL);
						pdSetActive(port, slot, 1);
						break;
					case TASK_SET_ACT_ALIGN:
						p->buttonDataReady = 0;
						SetEventFlag(p->eventflag, EF_SET_ACT_ALIGN);
						WaitEventFlag(p->eventflag, EF_PAD_TRANSFER_START, WEF_CLEAR, NULL);
						pdSetActive(port, slot, 1);
						break;
					case TASK_SET_BUTTON_INFO:
						p->buttonDataReady = 0;
						SetEventFlag(p->eventflag, EF_SET_BUTTON_INFO);
						WaitEventFlag(p->eventflag, EF_PAD_TRANSFER_START, WEF_CLEAR, NULL);
						pdSetActive(port, slot, 1);
						break;
					case TASK_SET_VREF_PARAM:
						p->buttonDataReady = 0;
						SetEventFlag(p->eventflag, EF_SET_VREF_PARAM);
						WaitEventFlag(p->eventflag, EF_PAD_TRANSFER_START, WEF_CLEAR, NULL);
						pdSetActive(port, slot, 1);
						break;
					}
				}
			}
		}
		vblankData.stopTransfer = 0;
		WaitClearEvent(vblankData.eventflag, EF_VB_TRANSFER_DONE, WEF_AND | WEF_CLEAR, NULL);
		if (openSlots[0] != 0 || openSlots[1] != 0) {
			for (port = 0; port < PAD_NPORTS; port++) {
				for (slot = 0; slot < PAD_NSLOTS; slot++) {
					p = &padState[port][slot];
					if (pdIsActive(port, slot) == 1) {
						SetEventFlag(p->eventflag, EF_PAD_TRANSFER_DONE);
						WaitEventFlag(p->eventflag, EF_TASK_DONE, WEF_CLEAR, NULL);
					}
				}
			}
		}
		DmaSendEE();
	}
}

static inline void SetupConfigTransfer(padState_t *pstate, int port, int slot)
{
	pdSetCtrl1(port, slot, sio2CmdGetPortCtrl1(PAD_ID_CONFIG, pstate->stat70bit, pstate->model));
	pdSetCtrl2(port, slot, sio2CmdGetPortCtrl2(PAD_ID_CONFIG, pstate->stat70bit));
	pdSetRegData(port, slot, pdGetRegData(PAD_ID_CONFIG));
	pdSetInSize(port, slot, pdGetInSize(PAD_ID_CONFIG));
	pdSetOutSize(port, slot, pdGetOutSize(PAD_ID_CONFIG));
}

static inline void SendCommand(padState_t *pstate, int port, int slot)
{
	pdSetInBuffer(port, slot, 0, pstate->inbuffer);
	SetEventFlag(pstate->eventflag, EF_PAD_TRANSFER_START);
	WaitClearEvent(pstate->eventflag, EF_PAD_TRANSFER_DONE, WEF_AND | WEF_CLEAR, NULL);
}

static inline void ReadReply(padState_t *pstate, int port, int slot)
{
	pdGetOutBuffer(port, slot, 0, pstate->outbuffer);
	if (pstate->stat70bit == 1)
		shiftarray(pstate->outbuffer);
}

/*
 * The commands below set up the transfer of their slot, wait for the main
 * thread to run it and return 1 if the controller answered; most of those
 * of the configuration mode, only if it answered from that mode.
 */
static int ReadData(padState_t *pstate)
{
	int port = pstate->port;
	int slot = pstate->slot;
	int i;
	int ret = 0;

	pdSetCtrl1(port, slot, sio2CmdGetPortCtrl1(pstate->modeCurId, pstate->stat70bit, pstate->model));
	pdSetCtrl2(port, slot, sio2CmdGetPortCtrl2(pstate->modeCurId, pstate->stat70bit));
	pdSetRegData(port, slot, pdGetRegData(pstate->modeCurId));
	pdSetInSize(port, slot, pdGetInSize(pstate->modeCurId));
	pdSetOutSize(port, slot, pdGetOutSize(pstate->modeCurId));
	for (i = 0; i < PAD_BUFFER_SIZE; i++) {
		pstate->inbuffer[i] = 0;
		pstate->outbuffer[i] = 0;
	}
	sio2CmdSetReadData(pstate->modeCurId, pstate->inbuffer);
	for (i = 0; i < pstate->actDirectSize; i++) {
		if (pstate->actAlignData[i] != PAD_ACT_UNUSED)
			pstate->inbuffer[i + 3] = pstate->actDirectData[i];
		else
			pstate->inbuffer[i + 3] = 0;
	}
	SendCommand(pstate, port, slot);
	if (pdGetError(port, slot) == 0) {
		ReadReply(pstate, port, slot);
		ret = 1;
	}
	SetEventFlag(pstate->eventflag, EF_TASK_DONE);
	return ret;
}

/* Finds what is on the slot; returns 1, with its id in modeCurId, for a type of controller the driver knows. */
static int PadIsSupported(padState_t *pstate)
{
	int port = pstate->port;
	int slot = pstate->slot;
	int id;
	int ret = 0;

	pdSetCtrl1(port, slot, sio2CmdGetPortCtrl1(0, pstate->stat70bit, pstate->model));
	pdSetCtrl2(port, slot, sio2CmdGetPortCtrl2(0, pstate->stat70bit));
	pdSetRegData(port, slot, pdGetRegData(0));
	pdSetInSize(port, slot, pdGetInSize(0));
	pdSetOutSize(port, slot, pdGetOutSize(0));
	sio2CmdSetReadData(0, pstate->inbuffer);
	SendCommand(pstate, port, slot);
	if (pdGetError(port, slot) == 0) {
		ReadReply(pstate, port, slot);
		if (pstate->outbuffer[1] != 0 && sio2cmdCheckId(pstate->outbuffer[1]) == 1) {
			id = pstate->outbuffer[1];
			if (id != 0 && sio2cmdCheckId(id) == 1) {      /* redundant as written */
				pstate->modeCurId = id;
				ret = 1;
			}
		}
	}
	SetEventFlag(pstate->eventflag, EF_TASK_DONE);
	return ret;
}

static int EnterConfigMode(int id, padState_t *pstate)
{
	int port = pstate->port;
	int slot = pstate->slot;
	int ret = 0;

	pdSetCtrl1(port, slot, sio2CmdGetPortCtrl1(id, pstate->stat70bit, pstate->model));
	pdSetCtrl2(port, slot, sio2CmdGetPortCtrl2(id, pstate->stat70bit));
	pdSetRegData(port, slot, pdGetRegData(id));
	pdSetInSize(port, slot, pdGetInSize(id));
	pdSetOutSize(port, slot, pdGetOutSize(id));
	sio2CmdSetEnterConfigMode(id, pstate->inbuffer);
	SendCommand(pstate, port, slot);
	if (pdGetError(port, slot) == 0) {
		ReadReply(pstate, port, slot);
		ret = 1;
	}
	SetEventFlag(pstate->eventflag, EF_TASK_DONE);
	return ret;
}

static int ExitConfigMode(padState_t *pstate)
{
	int port = pstate->port;
	int slot = pstate->slot;
	int ret = 0;

	SetupConfigTransfer(pstate, port, slot);
	sio2CmdSetExitConfigMode(PAD_ID_CONFIG, pstate->inbuffer);
	SendCommand(pstate, port, slot);
	if (pdGetError(port, slot) == 0) {
		ReadReply(pstate, port, slot);
		ret = 1;
	}
	SetEventFlag(pstate->eventflag, EF_TASK_DONE);
	return ret;
}

static int SetMainMode(padState_t *pstate)
{
	int port = pstate->port;
	int slot = pstate->slot;
	int ret = 0;

	SetupConfigTransfer(pstate, port, slot);
	sio2CmdSetSetMainMode(PAD_ID_CONFIG, pstate->inbuffer);
	pstate->inbuffer[3] = pstate->mode;
	pstate->inbuffer[4] = pstate->lock;
	SendCommand(pstate, port, slot);
	if (pdGetError(port, slot) == 0) {
		ReadReply(pstate, port, slot);
		if (pstate->outbuffer[1] == PAD_ID_CONFIG)
			ret = 1;
	}
	SetEventFlag(pstate->eventflag, EF_TASK_DONE);
	return ret;
}

static int SetActAlign(padState_t *pstate)
{
	int port = pstate->port;
	int slot = pstate->slot;
	int i;
	int ret = 0;

	SetupConfigTransfer(pstate, port, slot);
	sio2CmdSetSetActAlign(PAD_ID_CONFIG, pstate->inbuffer);
	for (i = 0; i < PAD_ACT_BYTES; i++)
		pstate->inbuffer[i + 3] = pstate->actAlignData[i];
	SendCommand(pstate, port, slot);
	if (pdGetError(port, slot) == 0) {
		ReadReply(pstate, port, slot);
		if (pstate->outbuffer[1] == PAD_ID_CONFIG)
			ret = 1;
	}
	SetEventFlag(pstate->eventflag, EF_TASK_DONE);
	return ret;
}

static int QueryModel(padState_t *pstate)
{
	int port = pstate->port;
	int slot = pstate->slot;
	int ret = 0;

	SetupConfigTransfer(pstate, port, slot);
	sio2CmdSetQueryModel(PAD_ID_CONFIG, pstate->inbuffer);
	SendCommand(pstate, port, slot);
	if (pdGetError(port, slot) == 0) {
		ReadReply(pstate, port, slot);
		if (pstate->outbuffer[1] == PAD_ID_CONFIG) {
			pstate->numActuators = pstate->outbuffer[6];
			pstate->model = pstate->outbuffer[3];
			pstate->numModes = pstate->outbuffer[4];
			pstate->modeCurOffs = pstate->outbuffer[5];
			pstate->numActComb = pstate->outbuffer[7];
			if (pstate->numActuators >= 4)
				pstate->numActuators = 4;
			if (pstate->numActComb >= 4)
				pstate->numActComb = 4;
			if (pstate->numModes >= 4)
				pstate->numModes = 4;
			ret = 1;
		}
	}
	SetEventFlag(pstate->eventflag, EF_TASK_DONE);
	return ret;
}

static int QueryAct(int val, padState_t *pstate)
{
	int port = pstate->port;
	int slot = pstate->slot;
	int ret = 0;

	SetupConfigTransfer(pstate, port, slot);
	sio2CmdSetQueryAct(PAD_ID_CONFIG, pstate->inbuffer);
	pstate->inbuffer[3] = val;
	SendCommand(pstate, port, slot);
	if (pdGetError(port, slot) == 0) {
		ReadReply(pstate, port, slot);
		if (pstate->outbuffer[1] == PAD_ID_CONFIG) {
			pstate->actData[val][0] = pstate->outbuffer[5];
			pstate->actData[val][1] = pstate->outbuffer[6];
			pstate->actData[val][2] = pstate->outbuffer[7];
			pstate->actData[val][3] = pstate->outbuffer[8];
			ret = 1;
		}
	}
	SetEventFlag(pstate->eventflag, EF_TASK_DONE);
	return ret;
}

static int QueryComb(int val, padState_t *pstate)
{
	int port = pstate->port;
	int slot = pstate->slot;
	int ret = 0;

	SetupConfigTransfer(pstate, port, slot);
	sio2CmdSetQueryComb(PAD_ID_CONFIG, pstate->inbuffer);
	pstate->inbuffer[3] = val;
	SendCommand(pstate, port, slot);
	if (pdGetError(port, slot) == 0) {
		ReadReply(pstate, port, slot);
		if (pstate->outbuffer[1] == PAD_ID_CONFIG) {
			pstate->combData[val][0] = pstate->outbuffer[5];
			pstate->combData[val][1] = pstate->outbuffer[6];
			pstate->combData[val][2] = pstate->outbuffer[7];
			pstate->combData[val][3] = pstate->outbuffer[8];
			ret = 1;
		}
	}
	SetEventFlag(pstate->eventflag, EF_TASK_DONE);
	return ret;
}

static int QueryMode(int val, padState_t *pstate)
{
	int port = pstate->port;
	int slot = pstate->slot;
	int ret = 0;

	SetupConfigTransfer(pstate, port, slot);
	sio2CmdSetQueryMode(PAD_ID_CONFIG, pstate->inbuffer);
	pstate->inbuffer[3] = val;
	SendCommand(pstate, port, slot);
	if (pdGetError(port, slot) == 0) {
		ReadReply(pstate, port, slot);
		if (pstate->outbuffer[1] == PAD_ID_CONFIG) {
			ret = 1;
			pstate->modeTable[val] = (pstate->outbuffer[5] << 8) + pstate->outbuffer[6];
		}
	}
	SetEventFlag(pstate->eventflag, EF_TASK_DONE);
	return ret;
}

static int VrefParam(int val, padState_t *pstate)
{
	int port = pstate->port;
	int slot = pstate->slot;
	int ret = 0;

	pdSetCtrl1(port, slot, sio2CmdGetPortCtrl1(PAD_ID_CONFIG, pstate->stat70bit, pstate->model));
	pdSetCtrl2(port, slot, sio2CmdGetPortCtrl2(PAD_ID_CONFIG, pstate->stat70bit));
	pdSetRegData(port, slot, pdGetRegData(PAD_ID_CONFIG));
	pdSetInSize(port, slot, PAD_CONFIG_SIZE);
	pdSetOutSize(port, slot, PAD_CONFIG_SIZE);
	sio2CmdSetSetVrefParam(PAD_ID_CONFIG, pstate->inbuffer);
	pstate->inbuffer[3] = val;
	pstate->inbuffer[4] = pstate->modeParam[val];
	SendCommand(pstate, port, slot);
	if (pdGetError(port, slot) == 0) {
		ReadReply(pstate, port, slot);
		if (pstate->outbuffer[1] == PAD_ID_CONFIG)
			ret = 1;
	}
	SetEventFlag(pstate->eventflag, EF_TASK_DONE);
	return ret;
}

static int QueryButtonMask(padState_t *pstate)
{
	int port = pstate->port;
	int slot = pstate->slot;
	int ret = 0;

	SetupConfigTransfer(pstate, port, slot);
	sio2CmdSetQueryButtonMask(PAD_ID_CONFIG, pstate->inbuffer);
	SendCommand(pstate, port, slot);
	if (pdGetError(port, slot) == 0) {
		ReadReply(pstate, port, slot);
		if (pstate->outbuffer[8] == PAD_DATA_START) {
			pstate->buttonMask[0] = pstate->outbuffer[3];
			pstate->buttonMask[1] = pstate->outbuffer[4];
			pstate->buttonMask[2] = pstate->outbuffer[5];
			pstate->buttonMask[3] = pstate->outbuffer[6];
		} else {
			pstate->buttonMask[0] = 0;
			pstate->buttonMask[1] = 0;
			pstate->buttonMask[2] = 0;
			pstate->buttonMask[3] = 0;
		}
		ret = 1;
	}
	SetEventFlag(pstate->eventflag, EF_TASK_DONE);
	return ret;
}

static int SetButtonInfo(padState_t *pstate)
{
	int port = pstate->port;
	int slot = pstate->slot;
	int i;
	int ret = 0;

	SetupConfigTransfer(pstate, port, slot);
	sio2CmdSetSetButtonInfo(PAD_ID_CONFIG, pstate->inbuffer);
	for (i = 0; i < 4; i++)
		pstate->inbuffer[i + 3] = pstate->buttonInfo[i];
	SendCommand(pstate, port, slot);
	if (pdGetError(port, slot) == 0) {
		ReadReply(pstate, port, slot);
		if (pstate->outbuffer[1] == PAD_ID_CONFIG)
			ret = 1;
	}
	SetEventFlag(pstate->eventflag, EF_TASK_DONE);
	return ret;
}

/* Adds up the current the motors switched on draw on all the open slots but one. */
static int ActDirectTotal(int port, int slot)
{
	padState_t *pstate;
	int *slots;
	int total = 0;
	int p, s, i;

	for (p = 0; p < padGetPortMax(); p++) {
		slots = &openSlots[p];
		for (s = 0; s < padGetSlotMax(p); s++) {
			if (port == p && slot == s)
				continue;
			if (((*slots >> s) & 1) == 0)
				continue;
			pstate = &padState[p][s];
			if (pstate->modeCurId == 0)
				continue;
			for (i = 0; i < pstate->actDirectSize; i++) {
				int a = pstate->actAlignData[i];

				if (a != PAD_ACT_UNUSED
				    && pstate->actDirectData[a]
				        != 0) /* NOTE: bug: indexes commands by motor, not byte */
					total += pstate->actData[a][3];
			}
		}
	}
	return total;
}

/* Switches off the motors of the new settings that would draw more than the controllers may together. */
static int CheckActDirectTotal(int port, int slot, u_char *data)
{
	padState_t *pstate;
	int i, a, sum;
	int total = ActDirectTotal(port, slot);

	pstate = &padState[port][slot];
	for (i = 0; i < PAD_ACT_BYTES; i++) {
		a = pstate->actAlignData[i];
		if (a != PAD_ACT_UNUSED
		    && data[a] != 0) { /* NOTE: bug: a remapped motor may select the wrong command byte */
			sum = total + pstate->actData[a][3];
			if (sum > ACT_CURRENT_MAX) {
				if (padman_warning)
					Kprintf("padman: Over Consumpt Max [%d][%d]\n", port, slot);
				data[a] = 0;
			} else {
				total = sum;
			}
		}
	}
	return 1;
}

/*
 * Reads the controller once a frame. An answer from another id, or from the
 * configuration mode, has QueryPadThread find the controller again, and so
 * do errors that add up to 10.
 */
static void UpdatePadThread(void)
{
	struct ThreadInfo info;
	padState_t *pstate;
	int port, slot;
	int i;
	int errors = 0;

	ReferThreadStatus(0, &info);
	pstate = (padState_t *)info.option;
	port = pstate->port;
	slot = pstate->slot;
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_UPDATE_PAD, WEF_AND | WEF_CLEAR, NULL);
		UpdateActDirect(pstate);
		if (ReadData(pstate) == 1) {
			errors = 0;
			if (pstate->outbuffer[2] != PAD_DATA_START) {
				pstate->buttonDataReady = 0;
				pstate->state = PAD_STATE_EXECCMD;
				pstate->currentTask = TASK_QUERY_PAD;
				StartThread(pstate->querypadTid, 0);
			} else if (pstate->outbuffer[1] != pstate->modeCurId) {
				pstate->buttonDataReady = 0;
				pstate->state = PAD_STATE_EXECCMD;
				pstate->currentTask = TASK_QUERY_PAD;
				StartThread(pstate->querypadTid, 0);
			} else if (pstate->outbuffer[1] == PAD_ID_CONFIG) {
				pstate->buttonDataReady = 0;
				pstate->state = PAD_STATE_EXECCMD;
				pstate->currentTask = TASK_QUERY_PAD;
				StartThread(pstate->querypadTid, 0);
			} else {
				for (i = 0; i < PAD_BUFFER_SIZE; i++)
					pstate->buttonStatus[i] = pstate->outbuffer[i];
				pstate->buttonDataReady = 1;
				if (pstate->modeConfig == MODE_CONFIG_QUERY_PAD)
					pstate->state = PAD_STATE_FINDCTP1;
				else
					pstate->state = PAD_STATE_STABLE;
				if (pstate->reqState == PAD_RSTAT_BUSY && pstate->runTask == TASK_NONE)
					pstate->reqState = PAD_RSTAT_COMPLETE;
			}
		} else {
			pstate->buttonDataReady = 0;
			pstate->state = PAD_STATE_ERROR;
			pstate->findPadRetries++;
			errors += pdGetError(port, slot);
			if (errors >= PAD_ERROR_LIMIT) {
				errors = 0;
				pstate->currentTask = TASK_QUERY_PAD;
				StartThread(pstate->querypadTid, 0);
			}
		}
	}
}

/*
 * Finds the controller, then in its configuration mode reads its model, the
 * motors, their combinations and the modes, sets the alignment of the motors
 * and, on a DUALSHOCK 2, reads the pressure button mask, and leaves the mode.
 * A controller found on an empty slot that is not in its first mode is only
 * put back in it.
 */
static void QueryPadThread(void)
{
	struct ThreadInfo info;
	padState_t *pstate;
	int i, n;
	int res;
	int id;
	u_char count;
	int modeCurId = PAD_ID_NONE;

	ReferThreadStatus(0, &info);
	pstate = (padState_t *)info.option;
	pstate->modeCurId = 0;
	pstate->modeConfig = MODE_CONFIG_NO_PAD;
	pstate->model = 0;
	pstate->numModes = 0;
	pstate->numActuators = 0;
	pstate->numActComb = 0;
	pstate->buttonDataReady = 0;
	pstate->actDirectSize = 0;
	pstate->findPadRetries = 0;
	for (n = 0; n < 4; n++) {
		pstate->buttonInfo[n] = 0;
		pstate->buttonMask[n] = 0;
	}
	pstate->actAlignData[0] = 0;
	pstate->actAlignData[1] = 1;
	for (n = 2; n < PAD_ACT_BYTES; n++)
		pstate->actAlignData[n] = PAD_ACT_UNUSED;
	for (n = 0; n < PAD_ACT_BYTES; n++)
		pstate->actDirectData[n] = 0;
	pstate->modeCurId = 0;      /* redundant as written */
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_QUERY_PAD, WEF_AND | WEF_CLEAR, NULL);
		if (PadIsSupported(pstate) == 1) {
			id = pstate->modeCurId;
			if (id != PAD_ID_NONE) {
				modeCurId = id;
				pstate->modeCurId = 0;
				pstate->state = PAD_STATE_EXECCMD;
				break;
			}
		}
		pstate->state = PAD_STATE_DISCONN;
		pstate->disconnected = 1;
	}
	if (pstate->disconnected != 0) {
		for (n = 0; n < PAD_ACT_BYTES; n++)
			pstate->actAlignData[n] = PAD_ACT_UNUSED;
	}
	i = 0;
retry:
	WaitClearEvent(pstate->eventflag, EF_QUERY_PAD, WEF_AND | WEF_CLEAR, NULL);
	res = EnterConfigMode(modeCurId, pstate);
	if (res == 1) {
		pstate->modeConfig = MODE_CONFIG_READY;
		DPRINTF(("padman: config mode (%d, %d)\n", pstate->port, pstate->slot));
	}
	if (res != 1) {
		if (++i < PAD_RETRIES)
			goto retry;
		pstate->modeConfig = MODE_CONFIG_QUERY_PAD;
		pstate->modeCurId = modeCurId;
		pstate->currentTask = TASK_UPDATE_PAD;
		ExitThread();
	}
	i = 0;
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_QUERY_PAD, WEF_AND | WEF_CLEAR, NULL);
		if (QueryModel(pstate) == 1)
			break;
		if (++i >= PAD_RETRIES) {
			pstate->modeCurId = 0;
			pstate->currentTask = TASK_UPDATE_PAD;
			ExitThread();
		}
	}
	if (pstate->disconnected == 1 && pstate->modeCurOffs != 0) {
		pstate->mode = 0;
		pstate->lock = 0;
		i = 0;
		while (1) {
			WaitClearEvent(pstate->eventflag, EF_QUERY_PAD, WEF_AND | WEF_CLEAR, NULL);
			if (SetMainMode(pstate) == 1)
				break;
			if (++i >= PAD_RETRIES) {
				pstate->reqState = PAD_RSTAT_FAILED;
				pstate->currentTask = TASK_UPDATE_PAD;
				ExitThread();
			}
		}
		pstate->modeCurId = 0;
		pstate->currentTask = TASK_UPDATE_PAD;
		pstate->disconnected = 0;
		ExitThread();
	}
	for (count = 0; count < pstate->numActuators; count++) {
		i = 0;
		while (1) {
			WaitClearEvent(pstate->eventflag, EF_QUERY_PAD, WEF_AND | WEF_CLEAR, NULL);
			if (QueryAct(count, pstate) == 1)
				break;
			if (++i >= PAD_RETRIES) {
				pstate->modeCurId = 0;
				pstate->currentTask = TASK_UPDATE_PAD;
				ExitThread();
			}
		}
	}
	for (count = 0; count < pstate->numActComb; count++) {
		i = 0;
		while (1) {
			WaitClearEvent(pstate->eventflag, EF_QUERY_PAD, WEF_AND | WEF_CLEAR, NULL);
			if (QueryComb(count, pstate) == 1)
				break;
			if (++i >= PAD_RETRIES) {
				pstate->modeCurId = 0;
				pstate->currentTask = TASK_UPDATE_PAD;
				ExitThread();
			}
		}
	}
	for (count = 0; count < pstate->numModes; count++) {
		i = 0;
		while (1) {
			WaitClearEvent(pstate->eventflag, EF_QUERY_PAD, WEF_AND | WEF_CLEAR, NULL);
			if (QueryMode(count, pstate) == 1)
				break;
			if (++i >= PAD_RETRIES) {
				pstate->modeCurId = 0;
				pstate->currentTask = TASK_UPDATE_PAD;
				ExitThread();
			}
		}
	}
	i = 0;
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_QUERY_PAD, WEF_AND | WEF_CLEAR, NULL);
		if (SetActAlign(pstate) == 1)
			break;
		if (++i >= PAD_RETRIES) {
			pstate->reqState = PAD_RSTAT_FAILED;
			pstate->currentTask = TASK_UPDATE_PAD;
			ExitThread();
		}
	}
	if (pstate->modeConfig == MODE_CONFIG_READY && (pstate->model & PAD_MODEL_DUALSHOCK2) == PAD_MODEL_DUALSHOCK2) {
		i = 0;
		while (1) {
			WaitClearEvent(pstate->eventflag, EF_QUERY_PAD, WEF_AND | WEF_CLEAR, NULL);
			if (QueryButtonMask(pstate) == 1)
				break;
			if (++i >= PAD_RETRIES) {
				pstate->modeCurId = 0;
				pstate->currentTask = TASK_UPDATE_PAD;
				ExitThread();
			}
		}
	}
	i = 0;
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_QUERY_PAD, WEF_AND | WEF_CLEAR, NULL);
		if (ExitConfigMode(pstate) == 1)
			break;
		if (++i >= PAD_RETRIES) {
			pstate->modeCurId = 0;
			pstate->currentTask = TASK_UPDATE_PAD;
			ExitThread();
		}
	}
	i = 0;
	do {
		WaitClearEvent(pstate->eventflag, EF_QUERY_PAD, WEF_AND | WEF_CLEAR, NULL);
		res = PadIsSupported(pstate);
		if (res != 1 && ++i >= PAD_RETRIES) {
			pstate->modeCurId = 0;
			pstate->currentTask = TASK_UPDATE_PAD;
			ExitThread();
		}
	} while (res != 1);
	modeCurId = pstate->modeCurId;
	pstate->state = PAD_STATE_EXECCMD;
	pstate->modeCurId = 0;      /* redundant as written */
	pstate->currentTask = TASK_UPDATE_PAD;
	pstate->disconnected = 0;
	pstate->modeCurId = modeCurId;
	ExitThread();
}

/*
 * The threads below carry out a request of the EE: they enter the
 * configuration mode, send the setting and leave the mode, and fail the
 * request after 10 tries of a step.
 */
static void SetMainModeThread(void)
{
	struct ThreadInfo info;
	padState_t *pstate;
	int i = 0;

	ReferThreadStatus(0, &info);
	pstate = (padState_t *)info.option;
	pstate->buttonDataReady = 0;
	pstate->state = PAD_STATE_EXECCMD;
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_SET_MAIN_MODE, WEF_AND | WEF_CLEAR, NULL);
		if (EnterConfigMode(pstate->modeCurId, pstate) == 1)
			break;
		if (++i >= PAD_RETRIES) {
			pstate->reqState = PAD_RSTAT_FAILED;
			pstate->currentTask = TASK_UPDATE_PAD;
			ExitThread();
		}
	}
	i = 0;
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_SET_MAIN_MODE, WEF_AND | WEF_CLEAR, NULL);
		if (SetMainMode(pstate) == 1)
			break;
		if (++i >= PAD_RETRIES) {
			pstate->reqState = PAD_RSTAT_FAILED;
			pstate->currentTask = TASK_UPDATE_PAD;
			ExitThread();
		}
	}
	i = 0;
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_SET_MAIN_MODE, WEF_AND | WEF_CLEAR, NULL);
		if (ExitConfigMode(pstate) == 1)
			break;
		if (++i >= PAD_RETRIES) {
			pstate->reqState = PAD_RSTAT_FAILED;
			pstate->currentTask = TASK_UPDATE_PAD;
			ExitThread();
		}
	}
	pstate->currentTask = TASK_UPDATE_PAD;
	ExitThread();
}

static void SetActAlignThread(void)
{
	struct ThreadInfo info;
	padState_t *pstate;
	int i = 0;

	ReferThreadStatus(0, &info);
	pstate = (padState_t *)info.option;
	pstate->buttonDataReady = 0;
	pstate->state = PAD_STATE_EXECCMD;
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_SET_ACT_ALIGN, WEF_AND | WEF_CLEAR, NULL);
		if (EnterConfigMode(pstate->modeCurId, pstate) == 1)
			break;
		if (++i >= PAD_RETRIES) {
			pstate->reqState = PAD_RSTAT_FAILED;
			pstate->currentTask = TASK_UPDATE_PAD;
			ExitThread();
		}
	}
	i = 0;
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_SET_ACT_ALIGN, WEF_AND | WEF_CLEAR, NULL);
		if (SetActAlign(pstate) == 1)
			break;
		if (++i >= PAD_RETRIES) {
			pstate->reqState = PAD_RSTAT_FAILED;
			pstate->currentTask = TASK_UPDATE_PAD;
			ExitThread();
		}
	}
	i = 0;
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_SET_ACT_ALIGN, WEF_AND | WEF_CLEAR, NULL);
		if (ExitConfigMode(pstate) == 1)
			break;
		if (++i >= PAD_RETRIES) {
			pstate->reqState = PAD_RSTAT_FAILED;
			pstate->currentTask = TASK_UPDATE_PAD;
			ExitThread();
		}
	}
	pstate->currentTask = TASK_UPDATE_PAD;
	ExitThread();
}

static void SetButtonInfoThread(void)
{
	struct ThreadInfo info;
	padState_t *pstate;
	int i = 0;
	int n;

	ReferThreadStatus(0, &info);
	pstate = (padState_t *)info.option;
	pstate->buttonDataReady = 0;
	pstate->state = PAD_STATE_EXECCMD;
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_SET_BUTTON_INFO, WEF_AND | WEF_CLEAR, NULL);
		if (EnterConfigMode(pstate->modeCurId, pstate) == 1)
			break;
		if (++i >= PAD_RETRIES) {
			pstate->reqState = PAD_RSTAT_FAILED;
			pstate->currentTask = TASK_UPDATE_PAD;
			ExitThread();
		}
	}
	i = 0;
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_SET_BUTTON_INFO, WEF_AND | WEF_CLEAR, NULL);
		if (SetButtonInfo(pstate) == 1)
			break;
		if (++i >= PAD_RETRIES) {
			pstate->reqState = PAD_RSTAT_FAILED;
			pstate->currentTask = TASK_UPDATE_PAD;
			ExitThread();
		}
	}
	for (n = 0; n < PAD_VREF_COUNT; n++) {
		i = 0;
		while (1) {
			WaitClearEvent(pstate->eventflag, EF_SET_BUTTON_INFO, WEF_AND | WEF_CLEAR, NULL);
			if (VrefParam(n, pstate) == 1)
				break;
			if (++i >= PAD_RETRIES) {
				pstate->reqState = PAD_RSTAT_FAILED;
				pstate->currentTask = TASK_UPDATE_PAD;
				ExitThread();
			}
		}
	}
	i = 0;
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_SET_BUTTON_INFO, WEF_AND | WEF_CLEAR, NULL);
		if (ExitConfigMode(pstate) == 1)
			break;
		if (++i >= PAD_RETRIES) {
			pstate->reqState = PAD_RSTAT_FAILED;
			pstate->currentTask = TASK_UPDATE_PAD;
			ExitThread();
		}
	}
	pstate->buttonInfoSet = 1;
	pstate->currentTask = TASK_UPDATE_PAD;
	ExitThread();
}

static void SetVrefParamThread(void)
{
	struct ThreadInfo info;
	padState_t *pstate;
	int i = 0;
	int n;

	ReferThreadStatus(0, &info);
	pstate = (padState_t *)info.option;
	pstate->buttonDataReady = 0;
	pstate->state = PAD_STATE_EXECCMD;
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_SET_VREF_PARAM, WEF_AND | WEF_CLEAR, NULL);
		if (EnterConfigMode(pstate->modeCurId, pstate) == 1)
			break;
		if (++i >= PAD_RETRIES) {
			pstate->reqState = PAD_RSTAT_FAILED;
			pstate->currentTask = TASK_UPDATE_PAD;
			ExitThread();
		}
	}
	for (n = 0; n < PAD_VREF_COUNT; n++) {
		i = 0;
		while (1) {
			WaitClearEvent(pstate->eventflag, EF_SET_VREF_PARAM, WEF_AND | WEF_CLEAR, NULL);
			if (VrefParam(n, pstate) == 1)
				break;
			if (++i >= PAD_RETRIES) {
				pstate->reqState = PAD_RSTAT_FAILED;
				pstate->currentTask = TASK_UPDATE_PAD;
				ExitThread();
			}
		}
	}
	i = 0;
	while (1) {
		WaitClearEvent(pstate->eventflag, EF_SET_VREF_PARAM, WEF_AND | WEF_CLEAR, NULL);
		if (ExitConfigMode(pstate) == 1)
			break;
		if (++i >= PAD_RETRIES) {
			pstate->reqState = PAD_RSTAT_FAILED;
			pstate->currentTask = TASK_UPDATE_PAD;
			ExitThread();
		}
	}
	pstate->currentTask = TASK_UPDATE_PAD;
	ExitThread();
}

static int ParseParams(int argc, char *argv[])
{
	int thpri_hi = PADMAN_THPRI_HI;
	int thpri_lo = PADMAN_THPRI_LO;
	int i;
	int pri;
	char *p;

	for (i = 1; i < argc; i++) {
		if (strncmp("thpri=", argv[i], 6) == 0) {
			p = argv[i] + 6;
			if (isdigit(*p)) {
				pri = strtol(p, NULL, 10);
				if (pri < USER_HIGHEST_PRIORITY || pri > USER_LOWEST_PRIORITY) {
					printf("PADMAN : invalid priority %d\n", pri);
					return 0;
				}
				thpri_hi = pri;
			}
			while (isdigit(*p))
				p++;
			if (*p == ',' && isdigit(p[1])) {
				pri = strtol(p + 1, NULL, 10);
				if (pri < USER_HIGHEST_PRIORITY || pri > USER_LOWEST_PRIORITY) {
					printf(" SDR driver error: invalid priority %d\n", pri);
					return 0;
				}
				thpri_lo = pri;
			}
			if (thpri_lo < thpri_hi) {
				printf("PADMAN : high prio thread must be higher than low prio thread\n");
				thpri_lo = thpri_hi;
			}
		}
	}
	vblankData.thpri_hi = thpri_hi;
	vblankData.thpri_lo = thpri_lo;
	return 1;
}

int start(int argc, char *argv[])
{
	vblankData.padman_init = 0;
	vblank_end = 0;
	vblankData.thpri_hi = PADMAN_THPRI_HI;
	vblankData.thpri_lo = PADMAN_THPRI_LO;
	if (argc >= 2)
		ParseParams(argc, argv);
	if (vblankData.thpri_hi != PADMAN_THPRI_HI || vblankData.thpri_lo != PADMAN_THPRI_LO) {
		if (padman_warning)
			Kprintf("padman: thread priority: high=%d, low=%d\n", vblankData.thpri_hi, vblankData.thpri_lo);
	}
	if (RegisterLibraryEntries(&_exp_padman) != 0) {
		if (padman_warning)
			Kprintf("padman: RegisterLibraryEntries Faild\n");
		return NO_RESIDENT_END;
	}
	if (InitRpcServers(vblankData.thpri_lo) == 0) {
		if (padman_warning)
			Kprintf("padman: sif_init Faild\n");
		return NO_RESIDENT_END;
	}
	return RESIDENT_END;
}

int padInit(void *pad_area)
{
	struct EventFlagParam event;
	struct ThreadParam thread;
	int state;

	if (vblankData.padman_init == 1)
		padEnd();
	padman_warning = 1;
	vblankData.init = 0;
	vblankData.stopTransfer = 1;
	vblankData.padEnd = 0;
	vblankData.pad_area = pad_area;
	sio2cmdReset();
	sio2cmdInitFindPads();
	sio2cmdInitMouse();
	sio2cmdInitNegicon();
	sio2cmdInitKonamiGun();
	sio2cmdInitDigital();
	sio2cmdInitJoystick();
	sio2cmdInitNamcoGun();
	sio2cmdInitAnalog();
	sio2cmdInitJogcon();
	sio2cmdInitConfig();
	pdReset();
	openSlots[0] = 0;
	openSlots[1] = 0;
	event.attr = EA_MULTI;
	event.initPattern = 0;
	vblankData.eventflag = CreateEventFlag(&event);
	if (vblankData.eventflag == 0) /* NOTE: bug: negative event and thread IDs pass these checks */
		return 0;
	thread.attr = TH_C;
	thread.entry = TransferThread;
	thread.stackSize = 0x800;
	thread.initPriority = vblankData.thpri_hi;
	vblankData.transferTid = CreateThread(&thread);
	if (vblankData.transferTid == 0)
		return 0;
	StartThread(vblankData.transferTid, 0);
	thread.attr = TH_C;
	thread.entry = MainThread;
	thread.stackSize = 0x1000;
	thread.initPriority = vblankData.thpri_lo;
	vblankData.mainTid = CreateThread(&thread);
	if (vblankData.mainTid != 0) {
		StartThread(vblankData.mainTid, 0);
		CpuSuspendIntr(&state);
		RegisterVblankHandler(VB_START, 16, VblankStart, &vblankData);
		RegisterVblankHandler(VB_END, 16, VblankEnd, &vblankData);
		CpuEnableIntr(state); /* NOTE: bug: enables interrupts regardless of the saved state */
		vblankData.init = 1;
		vblankData.padman_init = 1;
		return 1;
	}
	return 0;
}

int padEnd(void)
{
	int port, slot;
	int *slots;

	if (vblankData.padman_init == 0)
		return 1;
	for (port = 0; port < PAD_NPORTS; port++) {
		slots = &openSlots[port];
		for (slot = 0; slot < PAD_NSLOTS; slot++) {
			if ((*slots >> slot) & 1)
				padPortClose(port, slot, 1);
		}
	}
	SetEventFlag(vblankData.eventflag, EF_EXIT_THREAD);
	vblankData.padEnd = 1;
	WaitEventFlag(vblankData.eventflag, EF_VB_WAIT_THREAD_EXIT, WEF_OR | WEF_CLEAR, NULL);
	DeleteThreadsEventFlag(&vblankData);
	while (ReleaseVblankHandler(VB_START, VblankStart) != 0)
		;
	while (ReleaseVblankHandler(VB_END, VblankEnd) != 0)
		;
	vblankData.padman_init = 0;
	return 1;
}

/*
 * Opens a slot: its pad area on the EE, its event flag and threads; buf gets
 * the address of the slot's two motor setting buffers, which the EE writes in turn.
 */
int padPortOpen(int port, int slot, int pad_area_ee_addr, u_int *buf)
{
	padState_t *pstate;
	int *slots;
	struct EventFlagParam event;
	struct ThreadParam thread;

	if ((u_int)port >= PAD_NPORTS || (u_int)slot >= PAD_NSLOTS)
		return 0;
	pstate = &padState[port][slot];
	*buf = (u_int)pstate->ee_actDirect;
	slots = &openSlots[port];
	pstate->ee_actDirect[0].count = 0;
	pstate->ee_actDirect[1].count = 0;
	pstate->ee_actDirect[0].valid = 0;
	pstate->ee_actDirect[1].valid = 0;
	pstate->ee_actDirect[0].size = 0;
	pstate->ee_actDirect[1].size = 0;
	if ((*slots >> slot) & 1)
		return 0;
	pstate->port = port;
	pstate->slot = slot;
	*slots |= 1 << slot;
	pstate->state = PAD_STATE_EXECCMD;
	pstate->modeCurId = 0;
	pstate->reqState = PAD_RSTAT_COMPLETE;
	pstate->frame = 0;
	pstate->padarea_ee_addr = pad_area_ee_addr;
	pstate->buttonDataReady = 0;
	pstate->actDirectSize = 0;
	pstate->buttonInfoSet = 0;
	pstate->currentTask = TASK_NONE;
	pstate->runTask = TASK_NONE;
	pstate->unused_1c0 = 0;
	pstate->disconnected = 1;
	pstate->stat70bit = 0;
	event.attr = EA_MULTI;
	event.initPattern = 0;
	pstate->eventflag = CreateEventFlag(&event);
	if (pstate->eventflag == 0) /* NOTE: bug: negative event and thread IDs pass these checks */
		return 0;
	thread.option = (u_int)pstate;
	thread.attr = TH_C;
	thread.entry = UpdatePadThread;
	thread.stackSize = PAD_POLL_STACK;
	thread.initPriority = vblankData.thpri_lo;
	pstate->updatepadTid = CreateThread(&thread);
	if (pstate->updatepadTid == 0)
		return 0;
	thread.option = (u_int)pstate;
	thread.attr = TH_C;
	thread.entry = QueryPadThread;
	thread.stackSize = PAD_POLL_STACK;
	thread.initPriority = vblankData.thpri_lo;
	pstate->querypadTid = CreateThread(&thread);
	if (pstate->querypadTid == 0)
		return 0;
	thread.option = (u_int)pstate;
	thread.attr = TH_C;
	thread.entry = SetMainModeThread;
	thread.stackSize = PAD_COMMAND_STACK;
	thread.initPriority = vblankData.thpri_lo;
	pstate->setmainmodeTid = CreateThread(&thread);
	if (pstate->setmainmodeTid == 0)
		return 0;
	thread.option = (u_int)pstate;
	thread.attr = TH_C;
	thread.entry = SetActAlignThread;
	thread.stackSize = PAD_COMMAND_STACK;
	thread.initPriority = vblankData.thpri_lo;
	pstate->setactalignTid = CreateThread(&thread);
	if (pstate->setactalignTid == 0)
		return 0;
	thread.option = (u_int)pstate;
	thread.attr = TH_C;
	thread.entry = SetButtonInfoThread;
	thread.stackSize = PAD_COMMAND_STACK;
	thread.initPriority = vblankData.thpri_lo;
	pstate->setbuttoninfoTid = CreateThread(&thread);
	if (pstate->setbuttoninfoTid == 0)
		return 0;
	thread.option = (u_int)pstate;
	thread.attr = TH_C;
	thread.entry = SetVrefParamThread;
	thread.stackSize = PAD_COMMAND_STACK;
	thread.initPriority = vblankData.thpri_lo;
	pstate->setvrefparamTid = CreateThread(&thread);
	if (pstate->setvrefparamTid == 0)
		return 0;
	if (pstate->currentTask >= TASK_QUERY_PAD)  /* redundant as written */
		return 0;
	pstate->currentTask = TASK_UPDATE_PAD;
	StartThread(pstate->updatepadTid, 0);
	return 1;
}

int padPortClose(int port, int slot, int wait)
{
	int *slots = &openSlots[port];
	padState_t *pstate = &padState[port][slot];
	u_long resbits = 0;

	if (((*slots >> slot) & 1) == 0)
		return 0;
	if (pstate->reqState == PAD_RSTAT_BUSY)
		return 0;
	pstate->runTask = TASK_PORT_CLOSE;
	pstate->taskTid = 0;
	pstate->reqState = PAD_RSTAT_BUSY;
	pstate->closeWait = wait;
	if (wait) {
		WaitEventFlag(pstate->eventflag, EF_PORT_CLOSE, WEF_AND | WEF_CLEAR, &resbits);
		DeleteEventFlag(pstate->eventflag);
		pstate->eventflag = 0;
	}
	return 1;
}

/* Button masks with the first byte of the reply in the high byte. */
#define PAD_BUTTON_RIGHT 0x2000
#define PAD_BUTTON_LEFT 0x8000
#define PAD_BUTTON_UP 0x1000
#define PAD_BUTTON_DOWN 0x4000
#define PAD_BUTTON_TRIANGLE 0x0010
#define PAD_BUTTON_CIRCLE 0x0020
#define PAD_BUTTON_CROSS 0x0040
#define PAD_BUTTON_SQUARE 0x0080
#define PAD_BUTTON_L1 0x0004
#define PAD_BUTTON_R1 0x0008
#define PAD_BUTTON_L2 0x0001
#define PAD_BUTTON_R2 0x0002

/* a pressure that reads zero while its button is held reads one; a released button reads zero */
#define PRESSURE_FIX(buttons, mask, press) \
    if ((buttons) & (mask)) { \
        if ((press) == 0) \
            (press) = 1; \
    } else { \
        if ((press) != 0) \
            (press) = 0; \
    }

/*
 * Fills what the EE reads as the buttons: 0 and the id, then the answer from
 * its fourth byte, and the 0x5a of its third byte at the end. Returns 32, or 0
 * with no data.
 */
int padSetupEEButtonData(int port, int slot, u_char *data)
{
	padState_t *pstate = &padState[port][slot];
	int i;

	if (pstate->buttonDataReady == 1) {
		u_short buttons;

		data[0] = 0;
		data[1] = pstate->modeCurId;
		data[PAD_BUFFER_SIZE - 1] = pstate->buttonStatus[2];
		for (i = 2; i < PAD_BUFFER_SIZE - 1; i++)
			data[i] = pstate->buttonStatus[i + 1];
		if (pstate->modeCurId == PAD_ID_MOUSE) {
			data[2] = 0xff;
			data[3] = 0xff;
			data[4] = 0;
			data[5] = 0;
		}
		if (pstate->modeCurId == PAD_ID_DUALSHOCK2) {
			buttons = ~((data[2] << 8) | data[3]);
			PRESSURE_FIX(buttons, PAD_BUTTON_RIGHT, data[8]);
			PRESSURE_FIX(buttons, PAD_BUTTON_LEFT, data[9]);
			PRESSURE_FIX(buttons, PAD_BUTTON_UP, data[10]);
			PRESSURE_FIX(buttons, PAD_BUTTON_DOWN, data[11]);
			PRESSURE_FIX(buttons, PAD_BUTTON_TRIANGLE, data[12]);
			PRESSURE_FIX(buttons, PAD_BUTTON_CIRCLE, data[13]);
			PRESSURE_FIX(buttons, PAD_BUTTON_CROSS, data[14]);
			PRESSURE_FIX(buttons, PAD_BUTTON_SQUARE, data[15]);
			PRESSURE_FIX(buttons, PAD_BUTTON_L1, data[16]);
			PRESSURE_FIX(buttons, PAD_BUTTON_R1, data[17]);
			PRESSURE_FIX(buttons, PAD_BUTTON_L2, data[18]);
			PRESSURE_FIX(buttons, PAD_BUTTON_R2, data[19]);
		}
		return PAD_BUFFER_SIZE;
	}
	data[0] = 0xff;
	for (i = 1; i < PAD_BUFFER_SIZE; i++)
		data[i] = 0;
	return 0;
}

int padGetModeConfig(int port, int slot)
{
	padState_t *pstate = &padState[port][slot];

	return pstate->modeConfig;
}

int padInfoAct(int port, int slot, int act, int val)
{
	padState_t *pstate = &padState[port][slot];

	if (pstate->currentTask != TASK_UPDATE_PAD)
		return 0;
	if (pstate->modeConfig < MODE_CONFIG_READY)
		return 0;
	if (act == -1)
		return pstate->numActuators;
	if (act >= pstate->numActuators)
		return -1;
	if (val == InfoActFunc)
		return pstate->actData[act][0];
	if (val == InfoActSub)
		return pstate->actData[act][1];
	if (val == InfoActSize)
		return pstate->actData[act][2];
	if (val == InfoActCurr)
		return pstate->actData[act][3];
	return -1;
}

int padInfoComb(int port, int slot, int listno, int offs)
{
	padState_t *pstate = &padState[port][slot];

	if (pstate->currentTask != TASK_UPDATE_PAD)
		return 0;
	if (pstate->modeConfig < MODE_CONFIG_READY)
		return -1;
	if (listno == -1)
		return pstate->numActComb;
	if (listno >= pstate->numActComb)
		return -1;
	if (offs == -1)
		return pstate->combData[listno][0];
	if (offs == 0)
		return pstate->combData[listno][1];
	if (offs == 1)
		return pstate->combData[listno][2];
	if (offs == 2)
		return pstate->combData[listno][3];
	return -1;
}

int padInfoMode(int port, int slot, int term, int offs)
{
	padState_t *pstate = &padState[port][slot];

	if (pstate->currentTask != TASK_UPDATE_PAD)
		return 0;
	if (pstate->reqState == PAD_RSTAT_BUSY)
		return 0;
	switch (term) {
	case InfoModeCurID:
		if (pstate->modeCurId == PAD_ID_CONFIG)
			return 0;
		return PAD_ID_HI(pstate->modeCurId);
	case InfoModeCurExID:
		if (pstate->modeConfig == MODE_CONFIG_QUERY_PAD)
			return 0;
		return pstate->modeTable[pstate->modeCurOffs];
	case InfoModeCurExOffs:
		if (pstate->modeConfig == MODE_CONFIG_QUERY_PAD)
			return 0;
		return pstate->modeCurOffs;
	case InfoModeIdTable:
		if (pstate->modeConfig == MODE_CONFIG_QUERY_PAD)
			return 0;
		if (offs == -1)
			return pstate->numModes;
		if (offs >= pstate->numModes)
			return 0;
		return pstate->modeTable[offs];
	}
	return -1;
}

int padSetActDirect(int port, int slot, u_char *data)
{
	padState_t *pstate = &padState[port][slot];
	int i;

	if (pstate->currentTask != TASK_UPDATE_PAD)
		return 0;
	CheckActDirectTotal(port, slot, data);
	for (i = 0; i < PAD_ACT_BYTES; i++)
		pstate->actDirectData[i] = data[i];
	pstate->actDirectSize = PAD_ACT_BYTES;
	return 1;
}

int padSetMainMode(int port, int slot, int mode, int lock)
{
	padState_t *pstate = &padState[port][slot];

	if (pstate->currentTask != TASK_UPDATE_PAD || pstate->modeConfig < MODE_CONFIG_READY
	    || mode >= pstate->numModes)
		return 0;
	if (pstate->reqState == PAD_RSTAT_BUSY)
		return 0;
	pstate->mode = mode;
	pstate->lock = lock;
	pstate->runTask = TASK_SET_MAIN_MODE;
	pstate->reqState = PAD_RSTAT_BUSY;
	pstate->taskTid = pstate->setmainmodeTid;
	return 1;
}

int padSetActAlign(int port, int slot, u_char *data)
{
	padState_t *pstate = &padState[port][slot];
	int i;

	if (pstate->currentTask != TASK_UPDATE_PAD)
		return 0;
	if (pstate->modeConfig < MODE_CONFIG_READY)
		return 0;
	if (pstate->reqState == PAD_RSTAT_BUSY)
		return 0;
	for (i = 0; i < PAD_ACT_BYTES; i++)
		pstate->actAlignData[i] = data[i];
	pstate->reqState = PAD_RSTAT_BUSY;
	pstate->runTask = TASK_SET_ACT_ALIGN;
	pstate->taskTid = pstate->setactalignTid;
	return 1;
}

int padSetVrefParam(int port, int slot, u_char *vparam)
{
	padState_t *pstate = &padState[port][slot];
	int i;

	if (pstate->currentTask != TASK_UPDATE_PAD)
		return 0;
	if (pstate->modeConfig < MODE_CONFIG_READY || pstate->model < 2)
		return 0;
	if (pstate->reqState == PAD_RSTAT_BUSY)
		return 0;
	for (i = 0; i < PAD_VREF_COUNT; i++)
		pstate->modeParam[i] = vparam[i];
	pstate->runTask = TASK_SET_VREF_PARAM;
	pstate->reqState = PAD_RSTAT_BUSY;
	pstate->taskTid = pstate->setvrefparamTid;
	return 1;
}

/* Asks for the pressure sensitivity of the buttons set in info, the 12 pressure buttons from bit 0. */
int padSetButtonInfo(int port, int slot, u_int info)
{
	padState_t *pstate = &padState[port][slot];
	int i;

	if (pstate->currentTask != TASK_UPDATE_PAD || pstate->modeConfig < MODE_CONFIG_READY
	    || (pstate->model & PAD_MODEL_DUALSHOCK2) == 0 || pstate->reqState == PAD_RSTAT_BUSY)
		return 0;
	info = (info << 6) | 0x3f;
	pstate->buttonInfo[0] = info;
	pstate->buttonInfo[1] = info >> 8;
	pstate->buttonInfo[2] = info >> 16;
	pstate->buttonInfo[3] = info >> 24;
	for (i = 0; i < PAD_VREF_COUNT; i++)
		pstate->modeParam[i] = 2;
	pstate->runTask = TASK_SET_BUTTON_INFO;
	pstate->reqState = PAD_RSTAT_BUSY;
	pstate->taskTid = pstate->setbuttoninfoTid;
	return 1;
}

int padGetButtonMask(int port, int slot)
{
	padState_t *pstate = &padState[port][slot];

	if (pstate->currentTask != TASK_UPDATE_PAD)
		return 0;
	if (pstate->modeConfig < MODE_CONFIG_READY || pstate->model < 2)
		return 0;
	return pstate->buttonMask[0] + (pstate->buttonMask[1] << 8) + (pstate->buttonMask[2] << 16)
	    + (pstate->buttonMask[3] << 24);
}

int padGetPortMax(void)
{
	return PAD_NPORTS;
}

int padGetSlotMax(int port)
{
	return sio2_mtap_get_slot_max(port);
}

int padGetModVersion(void)
{
	return Module.version;
}

int padSetMode(int mode)
{
	padman_warning = mode;
	return 1;
}
