/*
 * CDVDMAN: waiting for the commands of the drive, the state of the disc and
 * the drive, and the stream functions, which go to cdvdstm through its
 * cdrom_stm device.
 */

#include <kernel.h>
#include <sysmem.h>
#include <stdio.h>
#include <sysclib.h>
#include <ioman.h>
#include <kerror.h>
#include "cdvdman.h"
#include <cdvdreg.h>

extern cdvdman_internal cdvdman_istruct;

int cdvdman_sync_timeout = 15000;   /* in milliseconds, for CD_SYNC_TIMEOUT and CD_SYNC_TIMEOUT2 */
int cdvdman_stream_timeout = 5000;

#define SFNAME_MAX          1024

static char cdvdman_sfname[SFNAME_MAX];     /* the name sceCdLayerSearchFile() looks for */

static u_int sync_timeout_alarm_cb(void *userdata)
{
	SysClock *clock = userdata;

	Kprintf("Cdvd Time Out %d(msec)\n", clock->low / IOP_TICKS_PER_MS);
	return !sceCdBreak();
}

int sceCdSetTimeout(int param, int timeout)
{
	if (!sceCdCheckCmd() || cdvdman_istruct.checked_read)
		return 0;
	switch (param) {
	case CD_TIMEOUT_SYNC:
		cdvdman_sync_timeout = timeout;
		return 1;
	case CD_TIMEOUT_STREAM:
		cdvdman_stream_timeout = timeout;
		return 1;
	default:
		return 0;
	}
}

int sceCdSync(int mode)
{
	SysClock clock;
	struct EventFlagInfo efinfo;
	u_long efbits;

	VERBOSE_KPRINTF(1, ("sceCdSync: Call mode %d Com %x\n", mode, (u_char)cdvdman_istruct.command));
	switch (mode) {
	case CD_SYNC_WAIT:
		while (!sceCdCheckCmd() || cdvdman_istruct.checked_read)
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
		break;
	case CD_SYNC_CHECK:
		return !sceCdCheckCmd() || cdvdman_istruct.checked_read;
	case CD_SYNC_TIMEOUT:
		clock.hi = 0;
		clock.low = MSEC_TO_SYSCLOCK(cdvdman_sync_timeout);
		vSetAlarm(&clock, sync_timeout_alarm_cb, &clock);
		while (!sceCdCheckCmd() || cdvdman_istruct.checked_read)
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
		vCancelAlarm(sync_timeout_alarm_cb, &clock);
		break;
	case CD_SYNC_TIMEOUT_LONG:
		clock.hi = 0;
		clock.low = MSEC_TO_SYSCLOCK(30000);
		vSetAlarm(&clock, sync_timeout_alarm_cb, &clock);
		while (!sceCdCheckCmd() || cdvdman_istruct.checked_read)
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
		vCancelAlarm(sync_timeout_alarm_cb, &clock);
		break;
	case CD_SYNC_NCMD:
		while (!sceCdCheckCmd())
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
		break;
	case CD_SYNC_TIMEOUT2:
		clock.hi = 0;
		clock.low = MSEC_TO_SYSCLOCK(cdvdman_sync_timeout);
		vSetAlarm(&clock, sync_timeout_alarm_cb, &clock);
		while (!sceCdCheckCmd() || cdvdman_istruct.checked_read)
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
		vCancelAlarm(sync_timeout_alarm_cb, &clock);
		break;
	case CD_SYNC_ALL:
		while (!sceCdCheckCmd() || cdvdman_istruct.checked_read || cdvdman_ee_rpc_fno
		    || cdvdman_istruct.stream_flag) {
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
			if (cdvdman_ee_rpc_fno)
				DelayThread(8000);
		}
		break;
	case CD_SYNC_ALL_CHECK:
		return !sceCdCheckCmd() || cdvdman_istruct.checked_read || cdvdman_ee_rpc_fno
		    || cdvdman_istruct.stream_flag;
	case CD_SYNC_DMA:
		WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE | INTR_EF_DMA_DONE, WEF_OR, &efbits);
		ReferEventFlagStatus(cdvdman_interrupts_efid, &efinfo);
		if (!(efinfo.currPattern & INTR_EF_DMA_DONE)) {
			if (cdvdman_istruct.last_error == SCECdErNO)
				WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_DMA_DONE, WEF_AND, &efbits);
			else
				SetEventFlag(cdvdman_interrupts_efid, INTR_EF_DMA_DONE);
		}
		break;
	default:
		while (!sceCdCheckCmd() || cdvdman_istruct.checked_read)
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
		break;
	}
	VERBOSE_KPRINTF(1,
	    ("sceCdSync: Command= %d Error= %d\n", (u_char)cdvdman_istruct.command,
	        (u_char)cdvdman_istruct.last_error));
	return 0;
}

int sceCdSpinCtrlIOP(u_int speed)
{
	VERBOSE_KPRINTF(1, ("sceCdSpinCtrlIOP speed= %d\n", speed));
	cdvdman_spinctl = speed;
	return 1;
}

int sceCdLayerSearchFile(sceCdlFILE *fp, const char *name, int layer)
{
	int i;
	int ret;
	u_long efbits;

	if (PollEventFlag(cdvdman_sfile_event_id, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	for (i = 0; i < SFNAME_MAX - 1 && name[i] != '\0'; i++)
		cdvdman_sfname[i] = name[i];
	cdvdman_sfname[i] = '\0';
	cdvdman_srchspd = SCECdSpinNom;
	ret = CdSearchFileInner(fp, cdvdman_sfname, layer);
	vSetEventFlag(cdvdman_sfile_event_id, 1);
	return ret;
}

int sceCdSearchFile(sceCdlFILE *fp, const char *name)
{
	return sceCdLayerSearchFile(fp, name, 0);
}

int sceCdGetToc(u_char *toc)
{
	return cdvdman_gettoc(toc);
}

int sceCdDiskReady(int mode)
{
	int disktype;
	u_long efbits;

	efbits = 0;
	VERBOSE_KPRINTF(1, ("DISK READY call from iop\n"));
	switch (mode) {
	case CD_READY_WAIT:
		VERBOSE_KPRINTF(1, ("Wait Drive Ready %x\n", CDVDreg_READY));
		disktype = CDVDreg_TYPE;
		while ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) != CDVD_READY_DRDY
		    || cdvdman_istruct.checked_read || (disktype >= SCECdDETCT && disktype <= SCECdDETCTDVDD)) {
			vDelayThread(2000);
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
			disktype = CDVDreg_TYPE;
		}
		break;
	case CD_READY_REGISTER:
		return CDVDreg_READY;
	default:
		if ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) == CDVD_READY_DRDY
		    && !cdvdman_istruct.checked_read)
			break;
		VERBOSE_KPRINTF(1, ("Drive Not Ready\n"));
		return SCECdNotReady;
	}
	return SCECdComplete;
}

int sceCdGetDiskType(void)
{
	return CDVDreg_TYPE;
}

int sceCdStatus(void)
{
	int disktype;
	int status;
	u_int result;
	u_char rdata;

	disktype = CDVDreg_TYPE;
	status = CDVDreg_STATUS;
	if (disktype == SCECdNODISC && cdvdman_scmd_sender_03_30(&rdata, &result) == 1 && !result) {
		/* without a disc the drive does not report the tray: ask the mechacon */
		status &= ~SCECdStatShellOpen;
		if (rdata & CDVD_TRAY_OPEN)
			status |= SCECdStatShellOpen;
	}
	if (cdvdman_istruct.use_toc)
		status &= ~SCECdStatShellOpen;
	if (cdvdman_istruct.power_flag)
		status = -1;
	return status;
}

/* the BCD position of a sector on a CD, 150 sectors (2 seconds) after its number */
sceCdlLOCCD *sceCdIntToPos(int i, sceCdlLOCCD *p)
{
	int sec, min;

	i += CD_LEAD_IN;
	sec = i / CD_FRAMES_PER_SEC;
	min = sec / 60;
	p->sector = DEC2BCD(i - sec * CD_FRAMES_PER_SEC);
	p->second = DEC2BCD(sec - min * 60);
	p->minute = DEC2BCD(min);
	return p;
}

int sceCdPosToInt(sceCdlLOCCD *p)
{
	return (BCD2DEC(p->minute) * 60 + BCD2DEC(p->second)) * CD_FRAMES_PER_SEC + BCD2DEC(p->sector) - CD_LEAD_IN;
}

int sceCdStInit(u_int bufmax, u_int bankmax, void *buffer)
{
	cdstm_devctl req;
	int result;

	memset(&req, 0, sizeof(req));
	req.cmdid = STM_INIT;
	req.posszarg1 = bufmax;
	req.posszarg2 = bankmax;
	req.buffer = buffer;
	if (devctl("cdrom_stm0:", STM_DEVCTL, &req, sizeof(req), &result, sizeof(result)) < 0)
		result = 0;
	return result;
}

int sceCdStStart(u_int lbn, sceCdRMode *mode)
{
	cdstm_devctl req;
	int result;

	memset(&req, 0, sizeof(req));
	req.rmode.datapattern = mode->datapattern;
	req.rmode.spindlctrl = mode->spindlctrl;
	req.rmode.trycount = mode->trycount;
	req.cmdid = STM_START;
	req.posszarg1 = lbn;
	if (devctl("cdrom_stm0:", STM_DEVCTL, &req, sizeof(req), &result, sizeof(result)) < 0)
		result = 0;
	return result;
}

int sceCdStSeekF(u_int lsn)
{
	cdstm_devctl req;
	int result;

	memset(&req, 0, sizeof(req));
	req.cmdid = STM_SEEKF;
	req.posszarg1 = lsn;
	if (devctl("cdrom_stm0:", STM_DEVCTL, &req, sizeof(req), &result, sizeof(result)) < 0)
		result = 0;
	return result;
}

int sceCdStSeek(u_int lbn)
{
	cdstm_devctl req;
	int result;

	memset(&req, 0, sizeof(req));
	req.posszarg1 = lbn;
	req.cmdid = STM_SEEK;
	if (devctl("cdrom_stm0:", STM_DEVCTL, &req, sizeof(req), &result, sizeof(result)) < 0)
		result = 0;
	return result;
}

int sceCdStStop(void)
{
	cdstm_devctl req;
	int result;

	memset(&req, 0, sizeof(req));
	req.cmdid = STM_STOP;
	if (devctl("cdrom_stm0:", STM_DEVCTL, &req, sizeof(req), &result, sizeof(result)) < 0)
		result = 0;
	return result;
}

int sceCdStRead(u_int sectors, u_int *buffer, u_int mode, u_int *error)
{
	cdstm_devctl req;
	int ret;
	int result;

	memset(&req, 0, sizeof(req));
	req.cmdid = STM_READ; /* NOTE: bug: ignores mode and always waits for all sectors. */
	req.posszarg2 = sectors;
	req.buffer = buffer;
	ret = devctl("cdrom_stm0:", STM_DEVCTL_READ, &req, sizeof(req), &result, sizeof(result));
	*error = req.error;
	if (ret < 0)
		result = 0;
	return result;
}

int sceCdStPause(void)
{
	cdstm_devctl req;
	int result;

	memset(&req, 0, sizeof(req));
	req.cmdid = STM_PAUSE;
	if (devctl("cdrom_stm0:", STM_DEVCTL, &req, sizeof(req), &result, sizeof(result)) < 0)
		result = 0;
	return result;
}

int sceCdStResume(void)
{
	cdstm_devctl req;
	int result;

	memset(&req, 0, sizeof(req));
	req.cmdid = STM_RESUME;
	if (devctl("cdrom_stm0:", STM_DEVCTL, &req, sizeof(req), &result, sizeof(result)) < 0)
		result = 0;
	return result;
}

int sceCdStStat(void)
{
	cdstm_devctl req;
	int result;

	memset(&req, 0, sizeof(req));
	req.cmdid = STM_STAT;
	if (devctl("cdrom_stm0:", STM_DEVCTL, &req, sizeof(req), &result, sizeof(result)) < 0)
		result = 0;
	return result;
}
