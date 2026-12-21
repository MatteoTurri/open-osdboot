/* The RPC interface of libcdvd on the EE and CDVDFSV on the IOP. Include it
 * after libcdvd.h (EE) or cdvdman.h (IOP), which give the types. */
#ifndef CDVDFSV_H
#define CDVDFSV_H

#include <cdvd_rpc.h>

/* the server's debug setting, in the reply of the initialization */
#define CD_DEBUG_NONE       0xff
#define CD_DEBUG_ON         0xfe

#define CD_EE_CACHE_LINE    64
#define CD_SEARCH_PATH_SIZE 256
#define CD_RCHAIN_MAX       64      /* the reads of one sceCdReadChain */
#define CD_RCHAIN_IOP       1       /* in a buffer address: IOP memory */

/* ends of a read not aligned to the cache lines, sent back by the server */
struct cd_rdata {
	int head_size;              /* up to the first 64-byte boundary */
	int tail_size;              /* past the last one */
	u_char *head_dest;
	u_char *tail_dest;
	u_char head[CD_EE_CACHE_LINE];
	u_char tail[CD_EE_CACHE_LINE];
};

/* argument of sceCdSearchFile */
struct cd_search {
	sceCdlFILE file;
	char name[CD_SEARCH_PATH_SIZE];
	void *dest;                 /* where the server writes the file found */
};

/* The layer number follows the complete single-layer request. */
struct cd_layer_search {
	struct cd_search search;
	int layer;
};

/* the same from a library whose sceCdlFILE ends at the date */
struct cd_search_old {
	u_char file[sizeof(sceCdlFILE) - sizeof(u_int)];
	char name[CD_SEARCH_PATH_SIZE];
	void *dest;
};

/* argument of the reads of the N server, and of its seek */
struct cd_read_arg {
	u_int lsn;
	u_int sectors;
	void *buffer;
	sceCdRMode mode;
	struct cd_rdata *edges;     /* where the server sends the unaligned ends */
	u_int *progress;            /* where it writes the bytes read so far */
};

/* argument of a read through the drive's decoder */
struct cd_read_decode_arg {
	struct cd_read_arg read;
	int shift;
};

/* argument of sceCdReadChain: the list ends at an entry of -1 */
struct cd_rchain_arg {
	sceCdRChain chain[CD_RCHAIN_MAX + 1];
	sceCdRMode mode;
	u_int *progress;
};

/* Read requests dispatched by the N server. */
union cd_read_request {
	struct cd_read_arg read;
	struct cd_read_decode_arg decoded;
	struct cd_rchain_arg chain;
};

/* argument and reply of sceCdGetToc */
struct cd_toc_arg {
	void *dest;
};

struct cd_toc_reply {
	int result;
	int is_dvd;
};

/* reply of sceCdReadDiskID: the drive gives five bytes, the server sends six */
#define CD_DISK_ID_REPLY_BYTES  6

struct cd_disk_id_reply {
	int result;
	u_char id[CD_DISK_ID_REPLY_BYTES];
};

/* The N server also uses this cache line for single-word replies. */
union cd_ncmd_reply {
	int result;
	struct cd_toc_reply toc;
	struct cd_disk_id_reply disk_id;
	u_char bytes[CD_EE_CACHE_LINE];
};

/* argument of sceCdMmode; a longer request sets the mode only if flag is zero */
struct cd_mmode_arg {
	int media;
	char flag;
};

/* argument of sceCdSetTimeout */
struct cd_timeout_arg {
	int selector;
	int timeout_ms;
};

/* arguments of sceCdApplySCmd and sceCdApplyNCmd */
struct cd_scmd_arg {
	u_short cmd;
	u_short size;
	u_char data[16];
};

struct cd_ncmd_arg {
	u_short cmd;
	u_short size;
	u_char data[128];
};

/* reply of sceCdInit */
struct cd_init_reply {
	int result;
	int server_version;
	int driver_version;
	int debug;                  /* CD_DEBUG_ON, or 0 */
};

/* reply of the S server */
struct cd_sreply {
	int result;
	u_int stat;
	u_char data[1024];
};

/* The clock and ID commands put their payload immediately after the
 * result, without the separate status word of a configuration reply. */
struct cd_clock_reply {
	int result;
	sceCdCLOCK clock;
};

struct cd_id_reply {
	int result;
	u_int id[2];
};

/* the wake-up time of sceCdReadWakeUpTime and sceCdWriteWakeUpTime */
struct cd_wakeup {
	sceCdCLOCK clock;
	u_short userdata;
	int flags;
	u_int reason;
};

struct cd_wakeup_reply {
	int result;
	struct cd_wakeup time;
};

/* reply of sceCdReadDvdDualInfo */
struct cd_dual_reply {
	int result;
	int on_dual;
	u_int layer1_start;
};

/* reply of sceCdSendSCmd1D */
struct cd_scmd1d_reply {
	int result;
	u_int stat;
	u_int values[3];
};

/* libcdvd uses the same receive buffer for initialization and S commands. */
union cd_rpc_reply {
	u_char bytes[sizeof(struct cd_sreply)];
	struct cd_sreply scmd;
	struct cd_init_reply init;
	struct cd_clock_reply rtc;
	struct cd_id_reply machine;
	struct cd_wakeup_reply wakeup;
	struct cd_dual_reply dual;
	struct cd_scmd1d_reply scmd1d;
};

#endif /* CDVDFSV_H */
