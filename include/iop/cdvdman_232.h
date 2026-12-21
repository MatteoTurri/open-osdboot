/* The drive state and two reads of CDVDMAN 2.32 for CDVDFSV 2.32. */
#ifndef IOP_CDVDMAN_232_H
#define IOP_CDVDMAN_232_H

#include <cdvdman.h>

#define DVD_SINGLE_LAYER    0
#define DVD_PARALLEL_TRACK  1
#define DVD_OPPOSITE_TRACK  2
#define DVD_LAYER_UNKNOWN   0xff

#define CD_DECODE_OFF       0
#define CD_DECODE_ON        1
#define CD_DECODE_ONCE      2       /* cleared when the drive interrupts */

#define INTR_EF_DMA_DONE    0x20    /* no DMA transfer of channel 3 running */

typedef struct cdvdman_internal cdvdman_internal;
typedef int (*cdvd_dma3_callback)(cdvdman_internal *drive);

/* a DMA transfer of channel 3 that follows an N-command */
typedef struct {
	u_short blkwords;       /* the words of a block */
	u_short blkcount;
	void *maddress;
	cdvd_dma3_callback callback;
	u_short csectors;       /* sectors per DMA batch, zero for a single transfer */
	u_short howto;          /* the transfer mode of the drive */
	u_int msectors;         /* sectors remaining in the request */
} cdvd_dma3_param;

/* the state of the drive and of the command running: cdvdman_istruct, which cdvd.c defines
   volatile, as the interrupt handlers change it */
struct cdvdman_internal {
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
	cdvd_dma3_callback read_callback;
	int read_chunk;
	u_char scmd_flag;       /* 1 when no S-command is running */
	char scmd;
	u_char sdlen;
	u_char rdlen;
	char scmd_sd[SCMD_PARAM_SIZE];
	char scmd_rd[SCMD_REPLY_SIZE];
	int sync_error;
	int last_read_timeout;
	int power_flag;
	u_int layer_1_lsn;
	u_char use_toc;
	u_char opo_or_para;     /* the layers of a DVD: 0 one, 1 parallel, 2 opposite; 0xff unknown */
	u_char current_dvd;
	u_char dual_layer_emulation;    /* two discs stand for the two layers */
	u_int current_dvd_lsn;
	int check_version;
	int dec_shift;
	int dec_state;
	int no_dec_flag;
	cdvd_dma3_param dma3_param;
	int dma3sec;
	int drive_interrupt_pending;
	u_short dec_mode_set;
	u_short dec_mode_last_set;
	int next_wait_flag;
	int unused[10];         /* unused, but part of the layout */
};

/* sceCdRead0 uses the requested sector size and sceCdRV reads raw DVD sectors.
   A nonzero batch_sectors splits the DMA. The callback runs after each batch. */
int sceCdRead0(u_int lsn, u_int sectors, void *buf, sceCdRMode *mode, int batch_sectors, cdvd_dma3_callback callback);
int sceCdRV(u_int lsn, u_int sectors, void *buf, sceCdRMode *mode, int batch_sectors, cdvd_dma3_callback callback);

#endif /* IOP_CDVDMAN_232_H */
