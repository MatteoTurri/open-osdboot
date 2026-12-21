/* cdvdman: the CD/DVD drive, its mechanism controller and the cdrom device. */

#ifndef IOP_CDVDMAN_H
#define IOP_CDVDMAN_H

#include <types.h>

/* sceCdInit() */
#define SCECdINIT           0x00    /* initialize and wait for the drive */
#define SCECdINoD           0x01    /* initialize, do not wait */
#define SCECdEXIT           0x05    /* shut the library down */

/* sceCdRMode.spindlctrl */
#define SCECdSpinMax        0
#define SCECdSpinStm        0       /* the speed for streaming */
#define SCECdSpinNom        1       /* full speed, slower as errors occur */
#define SCECdSpinX1         2
#define SCECdSpinX2         3
#define SCECdSpinX4         4
#define SCECdSpinX12        5
#define SCECdSpinNm2        10
#define SCECdSpin1p6        11
#define SCECdSpinMx         20      /* the highest speed */

#define CD_SPIN_DVD4_CD2    12      /* drive speed codes for DVD and CD */
#define CD_RETRY_BASE       13      /* add the speed from CDVDreg_RETRYSPD */
#define CD_RETRY_SPIN       (CD_RETRY_BASE + 3)

#define CDDA_BYTES          2352
#define CDDA_SUBQ_BYTES     2368
#define CDDA_SUBCHANNEL_BYTES 2448
#define CD_TOC_BYTES        1024
#define DVD_TOC_BYTES       2064
#define CD_SECTOR_SHIFT     11
#define CD_SECTOR_BYTES     (1 << CD_SECTOR_SHIFT)
#define CD_SUBHEADER_BYTES  2328    /* the subheader and data */
#define CD_RAW_BYTES        2340
#define CD_HEADER_BYTES     12
#define DVD_RAW_BYTES       2064
#define DVD_PSN_BASE        0x30000 /* physical sector of LSN 0 */

/* sceCdRMode.datapattern */
#define SCECdSecS2352       0       /* CD audio */
#define SCECdSecS2368       1       /* CD audio with subchannel Q */
#define SCECdSecS2448       2       /* CD audio with all subchannels */
#define SCECdSecS2048       0       /* the data of a sector */
#define SCECdSecS2328       1       /* its subheader and data */
#define SCECdSecS2340       2       /* its header, subheader and data */

/* sceCdMmode() */
#define SCECdCD             1
#define SCECdDVD            2

/* sceCdGetError() */
#define SCECdErFAIL         -1      /* the error could not be read */
#define SCECdErNO           0x00
#define SCECdErABRT         0x01    /* the command was aborted */
#define SCECdErCMD          0x10    /* not a command of the drive */
#define SCECdErOPENS        0x11    /* the tray is open */
#define SCECdErNODISC       0x12
#define SCECdErNORDY        0x13    /* the drive is busy */
#define SCECdErCUD          0x14    /* not a command for this disc */
#define SCECdErIPI          0x20    /* the position is outside the disc */
#define SCECdErILI          0x21    /* the length is out of range */
#define SCECdErPRM          0x22    /* a parameter is wrong */
#define SCECdErREAD         0x30
#define SCECdErTRMOPN       0x31    /* the tray was opened during the read */
#define SCECdErEOM          0x32    /* the end of the disc was reached */
#define SCECdErSFRMTNG      0x38
#define SCECdErREADCF       0xfd    /* the read could not be started */
#define SCECdErREADCFR      0xfe

/* sceCdGetDiskType() */
#define SCECdGDTFUNCFAIL    -1
#define SCECdNODISC         0x00
#define SCECdDETCT          0x01    /* the type is not known yet */
#define SCECdDETCTCD        0x02
#define SCECdDETCTDVDS      0x03
#define SCECdDETCTDVDD      0x04
#define SCECdUNKNOWN        0x05
#define SCECdPSCD           0x10    /* a PlayStation CD */
#define SCECdPSCDDA         0x11    /* with audio tracks */
#define SCECdPS2CD          0x12
#define SCECdPS2CDDA        0x13
#define SCECdPS2DVD         0x14
#define SCECdCDDA           0xfd    /* an audio CD */
#define SCECdDVDV           0xfe    /* a video DVD */
#define SCECdDVDVR          0xfc    /* a DVD-Video recording */
#define SCECdIllegalMedia   0xff

/* sceCdSetTimeout() */
#define CD_TIMEOUT_SYNC     1
#define CD_TIMEOUT_STREAM   2

/* sceCdSync() */
#define CD_SYNC_WAIT        0       /* until the command and the read in progress end */
#define CD_SYNC_CHECK       1       /* 1 while they run, without waiting */
#define CD_SYNC_WAIT2       2       /* waits as CD_SYNC_WAIT */
#define CD_SYNC_TIMEOUT     3       /* wait, breaking them after the time of sceCdSetTimeout() */
#define CD_SYNC_TIMEOUT_LONG 4      /* the same after about 30 seconds */
#define CD_SYNC_NCMD        5       /* wait for the N-command only */
#define CD_SYNC_TIMEOUT2    6       /* as CD_SYNC_TIMEOUT */
#define CD_SYNC_ALL         16      /* wait also for the request of cdvdfsv and the stream */
#define CD_SYNC_ALL_CHECK   17
#define CD_SYNC_DMA         32      /* wait for DMA completion or a command error */

/* sceCdDiskReady() */
#define CD_READY_WAIT       0       /* until the drive is ready */
#define CD_READY_REGISTER   8       /* return the raw READY register */
#define SCECdComplete       0x02    /* ready */
#define SCECdNotReady       0x06

/* sceCdTrayReq() */
#define SCECdTrayOpen       0
#define SCECdTrayClose      1
#define SCECdTrayCheck      2       /* whether the tray has been opened since the last check */

/* sceCdStatus() */
#define SCECdStatStop       0x00
#define SCECdStatShellOpen  0x01
#define SCECdStatSpin       0x02
#define SCECdStatRead       0x06
#define SCECdStatPause      0x0a
#define SCECdStatSeek       0x12
#define SCECdStatEmg        0x20    /* an error */

/* the command a callback of sceCdCallback() is given */
#define SCECdFuncRead       1
#define SCECdFuncReadCDDA   2
#define SCECdFuncGetToc     3
#define SCECdFuncSeek       4
#define SCECdFuncStandby    5
#define SCECdFuncStop       6
#define SCECdFuncPause      7
#define SCECdFuncBreak      8
#define CD_FUNC_READ_ALT    9       /* reported to the callback as SCECdFuncRead */
#define CD_FUNC_READ_FULL   12
#define SCECdFuncReadDVD    14

/* sceCdStRead modes in 2.27. The 2.32 wrapper always blocks. */
#define STMNBLK             0
#define STMBLK              1

/* how a file is opened on the cdrom device, or'd with the speed: as a stream */
#define SCE_CdSTREAM        0x40000000

/* a position on a CD, in BCD */
typedef struct {
	u_char minute;
	u_char second;
	u_char sector;
	u_char track;
} sceCdlLOCCD;

/* how a read goes */
typedef struct {
	u_char trycount;        /* the retries, 0 for 256 */
	u_char spindlctrl;      /* SCECdSpin* */
	u_char datapattern;     /* SCECdSecS* */
	u_char pad;
} sceCdRMode;

/* a file found by sceCdSearchFile() */
typedef struct {
	u_int lsn;
	u_int size;
	char name[16];
	u_char date[8];
	u_int flag;
} sceCdlFILE;

/* sceCdReadClock(): every field in BCD */
typedef struct {
	u_char stat;            /* 0 if the clock could be read */
	u_char second;
	u_char minute;
	u_char hour;
	u_char pad;
	u_char day;
	u_char month;
	u_char year;            /* from 2000 */
} sceCdCLOCK;

/* an element of the list sceCdReadChain() reads, which ends with lbn -1 */
typedef struct {
	u_int lbn;
	u_int sectors;
	u_int buffer;           /* an address in the EE's memory, or the IOP's with bit 0 set */
} sceCdRChain;

/* the library cdvdman */
int sceCdInit(int mode);
int sceCdStandby(void);
int sceCdRead(u_int lbn, u_int sectors, void *buf, sceCdRMode *mode);
int sceCdSeek(u_int lbn);
int sceCdGetError(void);
int sceCdGetToc(u_char *toc);
int sceCdSearchFile(sceCdlFILE *fp, const char *name);
int sceCdSync(int mode);
int sceCdGetDiskType(void);
int sceCdDiskReady(int mode);
int sceCdTrayReq(int mode, u_int *traycnt);
int sceCdStop(void);
int sceCdPosToInt(sceCdlLOCCD *p);
sceCdlLOCCD *sceCdIntToPos(int i, sceCdlLOCCD *p);
int sceCdCheckCmd(void);
/* 1 if the command could be sent, the clock in rtc */
int sceCdReadClock(sceCdCLOCK *rtc);
int sceCdWriteClock(sceCdCLOCK *rtc);
int sceCdStatus(void);
int sceCdOpenConfig(int block, int mode, int nblocks, u_int *stat);
int sceCdCloseConfig(u_int *stat);
int sceCdReadConfig(void *buffer, u_int *stat);
int sceCdWriteConfig(const void *buffer, u_int *stat);
void *sceCdCallback(void (*func)(int));
int sceCdPause(void);
int sceCdBreak(void);
int sceCdReadCDDA(u_int lbn, u_int sectors, void *buf, sceCdRMode *mode);
u_int sceCdGetReadPos(void);
int sceCdCtrlADout(int mode, u_int *stat);
int sceCdNop(void);
void *sceGetFsvRbuf(void);
int sceCdstm0Cb(void (*func)(int));
int sceCdstm1Cb(void (*func)(int));
int sceCdSC(int code, int *param);
int sceCdRC(sceCdCLOCK *rtc);
int sceCdReadSUBQ(void *buffer, u_int *stat);
int sceCdApplyNCmd(u_char cmd, const void *in, u_int in_size);
int sceCdAutoAdjustCtrl(int mode, u_int *stat);
int sceCdStInit(u_int bufmax, u_int bankmax, void *buffer);
int sceCdStRead(u_int sectors, u_int *buffer, u_int mode, u_int *error);
int sceCdStSeek(u_int lbn);
int sceCdStStart(u_int lbn, sceCdRMode *mode);
int sceCdStStat(void);
int sceCdStStop(void);
int sceCdReadChain(sceCdRChain *tag, sceCdRMode *mode);
int sceCdStPause(void);
int sceCdStResume(void);
int sceCdCancelPOffRdy(u_int *stat);
int sceCdPowerOff(u_int *stat);
int sceCdMmode(int media);
int sceCdReadFull(u_int lsn, u_int sectors, void *buf, sceCdRMode *mode);
int sceCdStSeekF(u_int lsn);
void *sceCdPOffCallback(void (*func)(void *), void *addr);
int sceCdReadDiskID(u_int *id);
int sceCdSetTimeout(int param, int timeout);
int sceCdReadDvdDualInfo(int *on_dual, u_int *layer1_start);
int sceCdLayerSearchFile(sceCdlFILE *fp, const char *name, int layer);
int sceCdReadWakeUpTime(sceCdCLOCK *clock, u_short *userdata, u_int *wakeupreason, int *flags);
int sceCdWriteWakeUpTime(const sceCdCLOCK *clock, u_short userdata, int flags);
/* Sends command cmd with in_size bytes of parameters to the mechanism
   controller and puts its reply in out; 0 if it failed. */
int sceCdApplySCmd(u_char cmd, const void *in, u_int in_size, void *out);
int sceCdRE(u_int lsn, u_int sectors, void *buf, sceCdRMode *mode);
int sceCdRcBypassCtl(int mode, u_int *stat);
int sceCdSendSCmd1D(u_int *bit_count, u_int *high, u_int *low, u_int *stat);
/* The RPC passes a word. The drive receives only its low two bytes. */
int sceRemote2_7(u_int param, u_int *stat);

/* Reads the i.LINK ID of the console, 8 bytes, into buffer; 1 if the command could be sent,
   and its own error in stat. Not in the cdvdman of modlinux. */
int sceCdRI(u_char *buffer, u_int *stat);

/* Model name, console ID, GUID and model ID in CDVDMAN 2.27. */
int sceCdRM(char *buffer, u_int *stat);
int sceCdReadConsoleID(u_char *buffer, u_int *stat);
int sceCdReadGUID(u_int *guid);
int sceCdReadModelID(u_int *id);

/* Bits of the event flag returned by sceCdSC(CD_SC_INTR_EVENT). */
#define INTR_EF_NCMD_DONE    0x01   /* no N-command running */
#define INTR_EF_FSV_POWEROFF 0x04   /* the power button, which CDVDFSV passes on to the EE */
#define INTR_EF_STREAM       0x08   /* wakes a blocking stream reader */

/* sceCdSC(): its commands, and the stream selectors */
#define CD_SC_SCMD_EVENT    -25
#define CD_SC_DECODE_KEY    -24     /* requested by CDVDFSV, unhandled by CDVDMAN 2.32 */
#define CD_SC_DUAL_LSN      -23
#define CD_SC_CHECK_DUAL    -22
#define CD_SC_READ_TIMEOUT  -18
#define CD_SC_STM_TIMEOUT   -17
#define CD_SC_VERBOSE_ADDR  -16
#define CD_SC_SYNC_TIMEOUT  -15
#define CD_SC_STATE_ADDR    -14
#define CD_SC_BOOT_MODE     -13
#define CD_SC_NOP           -12
#define CD_SC_INTR_EVENT    -11
#define CD_SC_EE_RPC        -10
#define CD_SC_VERSION       -9
#define CD_SC_SPIN_CTRL     -8
#define CD_SC_CD36KEY       -4
#define CD_SC_READ2_FLAG    -3
#define CD_SC_SET_ERROR     -2
#define CD_SC_GET_STREAM    -1
#define CD_STREAM_OFF       0
#define CD_STREAM_IOP       1
#define CD_STREAM_EE        2

/* mechanism controller parameter and reply buffers, in bytes */
#define SCMD_PARAM_SIZE     16
#define SCMD_REPLY_SIZE     16

/* devctl() of the cdrom device */
#define CDIOC_READCLOCK     0x430c
#define CDIOC_READDISKID    0x431e
#define CDIOC_GETDISKTYP    0x431f
#define CDIOC_GETERROR      0x4320
#define CDIOC_TRAYREQ       0x4321
#define CDIOC_STATUS        0x4322
#define CDIOC_POWEROFF      0x4323
#define CDIOC_MMODE         0x4324
#define CDIOC_DISKRDY       0x4325
#define CDIOC_STREAMINIT    0x4327
#define CDIOC_BREAK         0x4328
#define CDIOC_SPINNOM       0x4380
#define CDIOC_SPINSTM       0x4381
#define CDIOC_TRYCNT        0x4382
#define CDIOC_SEEK          0x4383
#define CDIOC_STANDBY       0x4384
#define CDIOC_STOP          0x4385
#define CDIOC_PAUSE         0x4386
#define CDIOC_GETTOC        0x4387
#define CDIOC_SETTIMEOUT    0x4388
#define CDIOC_READDVDDUALINFO 0x4389
#define CDIOC_INIT          0x438a
#define CDIOC_SPINX1        0x438c
#define CDIOC_SPINX2        0x438d
#define CDIOC_SPINX4        0x438e
#define CDIOC_SPINX12       0x438f
#define CDIOC_SPINMX        0x4390
/* the id of the event flag of cdvdman's interrupts, an int, into buf */
#define CDIOC_GETINTREVENTFLG 0x4391
#define CDIOC_APPLYSCMD     0x4392

/* ioctl() of a file of the cdrom device: the speed of the following reads */
#define CDIOC_SPINCTRL      0x10000

/* ioctl2() of a file opened as a stream */
#define CIOCSTREAMPAUSE     0x630d
#define CIOCSTREAMRESUME    0x630e
#define CIOCSTREAMSTAT      0x630f

/* a bit of that event flag: the power button has been pressed */
#define CDEVF_POWEROFF      0x10

#endif /* IOP_CDVDMAN_H */
