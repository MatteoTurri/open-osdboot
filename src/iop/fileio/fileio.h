/*
 * FILEIO: what its parts share, and the protocol of the file server, as the
 * EE's library (libkernl's filestub.c) has it.
 */

#ifndef FILEIO_H
#define FILEIO_H

#include <types.h>
#include <ioman.h>

#define FILEIO_PRIO         0x60    /* of the server threads */

int fileio_main(void);
int iopheap_main(void);
int iopinfo_main(void);

#define FS_SERVER       0x80000001
#define FS_END_CMD      0x80000011  /* the completion of a request, to the EE */
#define FS_INTR_CMD     0x80000013  /* the power button was pressed */

#define FS_DMA_SHIFT    6
#define FS_DMA_ALIGN    (1 << FS_DMA_SHIFT) /* EE cache line */
#define FS_WRITE_ALIGN  16          /* one quadword */
#define FS_MAXFILES     32
#define FS_PATHMAX      1024
#define FS_ARGMAX       1024

/* requests */
#define FS_INIT         0xff

#define FS_OPEN         0
#define FS_CLOSE        1
#define FS_READ         2
#define FS_WRITE        3
#define FS_LSEEK        4
#define FS_IOCTL        5
#define FS_REMOVE       6
#define FS_MKDIR        7
#define FS_RMDIR        8
#define FS_DOPEN        9
#define FS_DCLOSE       10
#define FS_DREAD        11
#define FS_GETSTAT      12
#define FS_CHSTAT       13
#define FS_FORMAT       14
#define FS_ADDDRV       15
#define FS_DELDRV       16
#define FS_RENAME       17
#define FS_CHDIR        18
#define FS_SYNC         19
#define FS_MOUNT        20
#define FS_UMOUNT       21
#define FS_LSEEK64      22
#define FS_DEVCTL       23
#define FS_SYMLINK      24
#define FS_READLINK     25
#define FS_IOCTL2       26

/* the head of requests other than FS_INIT, which sends the reply address alone */
typedef struct {
	int sema;
	void *result;
	int rsize;
} fs_hdr;

typedef struct {
	fs_hdr hdr;
	int fd;
	int slot;                   /* the EE's descriptor, which names the open file */
} fs_close_pkt;

typedef struct {
	fs_hdr hdr;
	int flag;
	int mode;
	char name[FS_PATHMAX];
	int slot;                   /* the EE's descriptor, which names the open file */
} fs_open_pkt;

typedef struct {
	fs_hdr hdr;
	int fd;
	void *buf;
	int nbyte;
	int reserved;               /* unused, but part of the layout */
	int slot;                   /* the EE's descriptor, which names the open file */
} fs_read_pkt;

typedef struct {
	fs_hdr hdr;
	int fd;
	void *buf;
	int nbyte;
	int head;                   /* bytes up to the first 16-byte boundary */
	u_char data[FS_WRITE_ALIGN]; /* sent inline */
	int slot;                   /* the EE's descriptor, which names the open file */
} fs_write_pkt;

typedef struct {
	fs_hdr hdr;
	int fd;
	int offset;
	int whence;
	int slot;                   /* the EE's descriptor, which names the open file */
} fs_lseek_pkt;

typedef struct {
	fs_hdr hdr;
	int fd;
	long long offset;
	int whence;
	int slot;                   /* the EE's descriptor, which names the open file */
} fs_lseek64_pkt;

typedef struct {
	fs_hdr hdr;
	int fd;
	int request;
	char arg[FS_ARGMAX];
	void *buf;
	u_int buflen;
	u_int arglen;
} fs_ioctl_pkt;

typedef struct {
	fs_hdr hdr;
	char name[FS_PATHMAX];
} fs_name_pkt;

typedef struct {
	fs_hdr hdr;
	int flag;
	char name[FS_PATHMAX];
} fs_mkdir_pkt;

typedef struct {
	fs_hdr hdr;
	struct stat *buf;
	char name[FS_PATHMAX];
} fs_getstat_pkt;

typedef struct {
	fs_hdr hdr;
	iop_device_t *device;
} fs_adddrv_pkt;

typedef struct {
	fs_hdr hdr;
	u_int cbit;
	struct stat stat;
	char name[FS_PATHMAX];
} fs_chstat_pkt;

typedef struct {
	fs_hdr hdr;
	char oldname[FS_PATHMAX];
	char newname[FS_PATHMAX];
} fs_name2_pkt;

typedef struct {
	fs_hdr hdr;
	int reserved;               /* unused, but part of the layout */
	int flag;
	char name[FS_PATHMAX];
} fs_sync_pkt;

typedef struct {
	fs_hdr hdr;
	u_int bufsize;
	char *buf;
	char name[FS_PATHMAX];
} fs_readlink_pkt;

typedef struct {
	fs_hdr hdr;
	char name[FS_PATHMAX];
	char arg[FS_ARGMAX];
	int cmd;
	u_int arglen;
	void *buf;
	u_int buflen;
} fs_devctl_pkt;

typedef struct {
	fs_hdr hdr;
	char path[FS_PATHMAX];
	char blockdev[FS_PATHMAX];
	char arg[FS_ARGMAX];
	int arglen;
} fs_format_pkt;

typedef struct {
	fs_hdr hdr;
	char fsdev[FS_PATHMAX];
	char blockdev[FS_PATHMAX];
	char arg[FS_ARGMAX];
	int flag;
	int arglen;
} fs_mount_pkt;

/*
 * The completions. The EE's library reads each as its fs_reply: this head,
 * then the member of its union named in brackets below.
 */

/* the head of a completion: the head of its request, and the request */
typedef struct {
	int sema;
	int fno;
	void *result;
	int rsize;
} fs_reply_hdr;

/* the completion of most requests (ret) */
typedef struct {
	fs_reply_hdr hdr;
	int ret;
	int reserved[3];            /* unused, but part of the layout */
} fs_reply;

/* of lseek64() (ret64) */
typedef struct {
	fs_reply_hdr hdr;
	long long ret;
	int reserved[2];            /* unused, but part of the layout */
} fs_reply64;

/* the bytes of a read that cannot go by DMA (not on 64-byte boundaries), which the
   EE's library copies into place */
typedef struct {
	int head_size;              /* the whole short read or the bytes before DMA */
	int tail_size;              /* past the last one */
	u_char *head_dest;
	u_char *tail_dest;
	u_char head[FS_DMA_ALIGN];
	u_char tail[FS_DMA_ALIGN];
} fs_read_tail;

/* of read() (read: fs_read_reply) */
typedef struct {
	fs_reply_hdr hdr;
	int ret;
	fs_read_tail tail;
} fs_read_reply;

/* of dread() and getstat() (dread: fs_dread_reply, getstat: fs_getstat_reply): the EE's library
   copies the entry or the status to dest */
typedef struct {
	fs_reply_hdr hdr;
	int ret;
	void *dest;
	union {
		struct stat stat;
		struct dirent dirent;
	} u;
} fs_stat_reply;

/* of devctl(), readlink() and ioctl2() (buf: fs_buf_reply): size bytes of buf go to dest; also of
   ioctl(), of which the EE's library takes only ret */
typedef struct {
	fs_reply_hdr hdr;
	int ret;
	void *dest;
	u_int size;
	u_char buf[FS_ARGMAX];
} fs_buf_reply;

#endif /* FILEIO_H */
