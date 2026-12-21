/* CDVDMAN: what its files share. */

#ifndef CDVDMAN_PRIV_H
#define CDVDMAN_PRIV_H

#include <types.h>
#include <bcd.h>
#include <loadcore.h>
#include <cdvdman_227.h>
#include <cdvdstm.h>
#include <thbase.h>

/* debug output, by the level in cdvdman_verbose */
#define VERBOSE_PRINTF(level, args)     if (cdvdman_verbose >= (level)) printf args
#define VERBOSE_KPRINTF(level, args)    if (cdvdman_verbose >= (level)) Kprintf args

/* Each client consumes its own indication of a tray change. */
#define MEDIA_SEARCH        0
#define MEDIA_TRAY          1
#define MEDIA_FILE          2
#define MEDIA_CLIENTS       3

#define PVD_SECTOR          16
#define CD_READ_TRIES       16
#define CD_MAX_FILES        16
#define CD_PATH_BYTES       128
#define CD_FRAMES_PER_SEC   75
#define CD_LEAD_IN          (2 * CD_FRAMES_PER_SEC)

extern ModuleInfo Module;

/* the bits of the event flag of the interrupts (cdvdman_interrupts_efid) */
#define INTR_EF_POWEROFF    CDEVF_POWEROFF

/* a DMA transfer of channel 3 that follows an N-command */
typedef struct {
	u_short blkwords;       /* the words of a block */
	u_short blkcount;
	void *maddress;
	u_char howto;           /* the transfer mode of the drive */
} cdvd_dma3_param;

/* the state of the drive and of the command running: cdvdman_istruct, which cdvd.c defines
   volatile, as the interrupt handlers change it */
typedef struct {
	char command;           /* the N-command running */
	u_char last_error;
	char unused_byte;       /* unused, but part of the layout */
	char ncmd_intr_count;
	int wait_flag;          /* 1 when no command is running */
	int thread_id;
	int stream_flag;
	int checked_read;       /* zero or CHECK_* */
	int lsn;
	int destination;
	u_int total_sectors;
	u_int sectors_done;
	u_int chunk_sectors;
	int pattern;
	sceCdRMode cdrmode;
	u_int recover_status;
	int dvd_flag;
	u_int read_lsn;
	void *read_buf;
	u_int read_sectors;
	sceCdRMode read_mode;
	int retry_reads;
	int recovery_lsn;
	int completion_event;
	u_int completion_bits;
	u_char scmd_flag;       /* 1 when no S-command is running */
	char scmd;
	u_char sdlen;
	u_char rdlen;
	char scmd_sd[SCMD_PARAM_SIZE];
	char scmd_rd[SCMD_REPLY_SIZE];
	int last_read_timeout;
	int power_flag;
} cdvdman_internal;

/* an open file of the cdrom device */
typedef struct {
	u_int file_lsn;
	u_int read_pos;
	u_int file_size;
	u_int filemode;
	int fd_flags;           /* FD_* */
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

extern u_char *cdvdman_toc_ptr;
extern int cdvdman_scmd_event_id;
extern int cdvdman_sfile_event_id;
extern int cdvdman_ncmd_efid;
extern int cdvdman_file_lock;
extern int cdvdman_interrupts_efid;

extern u_char cdvdman_fsvrbuf[];

/* cdsearch.c */
int CdSearchFileInner(sceCdlFILE *fp, const char *name);
int sceCdSearchDir(char *dirname);
int sceCdReadDir(sceCdlFILE *fp, int dsec, int index);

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
int sceCdMV(u_char *buffer, u_int *stat);

#endif /* CDVDMAN_PRIV_H */
