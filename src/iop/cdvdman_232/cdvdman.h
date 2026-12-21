/* CDVDMAN: what its files share. */

#ifndef CDVDMAN_PRIV_H
#define CDVDMAN_PRIV_H

#include <types.h>
#include <bcd.h>
#include <loadcore.h>
#include <cdvdman_232.h>
#include <cdvdstm.h>
#include <thbase.h>

/* debug output, by the level in cdvdman_verbose */
#define VERBOSE_PRINTF(level, args)     if (cdvdman_verbose >= (level)) printf args
#define VERBOSE_KPRINTF(level, args)    if (cdvdman_verbose >= (level)) Kprintf args

/* Tray change flags cover indices zero through MEDIA_CLIENTS - 1. */
#define MEDIA_SEARCH        0
#define MEDIA_TRAY          1
#define MEDIA_FILE          2
#define MEDIA_CLIENTS       4
#define MEDIA_DUAL          4   /* outside the flag array */

#define PVD_SECTOR          16
#define CD_READ_TRIES       16
#define CD_MAX_FILES        16
#define CD_PATH_BYTES       128
#define CD_FRAMES_PER_SEC   75
#define CD_LEAD_IN          (2 * CD_FRAMES_PER_SEC)

extern ModuleInfo Module;

/* the bits of the event flag of the interrupts (cdvdman_interrupts_efid) */
#define INTR_EF_POWEROFF    CDEVF_POWEROFF

/* an open file of the cdrom device */
typedef struct {
	u_int file_lsn;
	u_int read_pos;
	u_int file_size;
	u_int filemode;
	int fd_flags;           /* FD_* */
	int fd_layer;
} cdvdman_fhinfo;

/* sceCdlFILE.flag: the flags of the directory record */
#define ISO_DIRECTORY       0x02

#define FD_OPEN             0x01
#define FD_STREAM           0x08

extern int cdvdman_verbose;
extern int cdvdman_srchspd;
extern int cdvdman_spinctl;
extern int cdvdman_iocache;
extern int cdvdman_sync_timeout;
extern int cdvdman_stream_timeout;
extern int cdvdman_ee_rpc_fno;

extern u_char *cdvdman_ptoc;
extern u_char *cdvdman_temp_buffer_ptr;
extern int cdvdman_scmd_event_id;
extern int cdvdman_sfile_event_id;
extern int cdvdman_ncmd_efid;
extern int cdvdman_fio_fsv_efid;
extern int cdvdman_interrupts_efid;

extern u_char cdvdman_fsvrbuf[];

/* cdvdman.c */
int cdvdman_l0check(int layer);

/* cdsearch.c */
int CdSearchFileInner(sceCdlFILE *fp, const char *name, int layer);
int sceCdSearchDir(char *dirname, int layer);
int sceCdReadDir(sceCdlFILE *fp, int dsec, int index, int layer);

/* cdvd.c */
int vSetAlarm(SysClock *clock, u_int (*handler)(void *), void *common);
int vCancelAlarm(u_int (*handler)(void *), void *common);
int vSetEventFlag(int evfid, u_long bitpattern);
int vDelayThread(int usec);
void cdvdman_init(void);
int cdvdman_gettoc(u_char *toc);
int cdvdman_scmd_sender_03_30(u_char *buf, u_int *status);
int cdvdman_mediactl(int code);
int sceCdSpinCtrlIOP(u_int speed);
int sceCdDecSet(u_int enable_xor, u_int enable_shift, u_int shiftval);
int DvdDual_infochk(void);
u_int sceCdLsnDualChg(u_int lsn);
int sceCdMV(u_char *buffer, u_int *stat);
int sceCdApplySCmd2(u_char cmd, const void *in, u_int in_size, void *out);

#endif /* CDVDMAN_PRIV_H */
