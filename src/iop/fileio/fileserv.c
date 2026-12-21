/*
 * FILEIO: the file server, the IOP's end of the EE's sceOpen(), sceRead() and
 * the other file calls. An open file has a thread for reads, writes, seeks
 * and close. Other operations such as ioctl run in separate threads.
 * A SIF command carries the result back to the EE.
 */

#include <kernel.h>
#include <sysmem.h>
#include <thmsgbx.h>
#include <sif.h>
#include <sifcmd.h>
#include <sifrpc.h>
#include <ioman.h>
#include <cdvdman.h>
#include <sysclib.h>
#include <stdio.h>
#include <errno.h>
#include "fileio.h"

#define FS_MAXTHREADS       32      /* requests in progress */
#define FS_MAXBUFS          4       /* transfer buffers in use */
#define FS_BUFSIZE          0x4000  /* the largest transfer buffer, halved until one fits */
#define FS_BUFTRIES         8       /* sizes tried, down to 128 bytes */
#define FS_REQSIZE          0xc40   /* a request, as the server keeps it */
#define FS_DMA_BASE(addr)   (((addr) >> FS_DMA_SHIFT) << FS_DMA_SHIFT)

#define FS_THREAD_STACK     0x1800
#define POWEROFF_STACK      0x800
#define POWEROFF_RETRY      128000  /* us */

/* the event flag bit set while a transfer buffer may be had */
#define EVF_BUF_FREE        1

/* a request for the thread of an open file */
typedef struct {
	MsgPacket msg;
	int fno;
	int mbxid;                  /* the message box of the file */
	union {
		fs_hdr hdr;
		fs_open_pkt open;
		fs_close_pkt close;
		fs_read_pkt read;
		fs_write_pkt write;
		fs_lseek_pkt lseek;
		fs_lseek64_pkt lseek64;
	} pkt;
} fs_msg;

static char __ps2_libinfo__[16] = "PsIIfileio  2340";

int fileio_debug = 0;
static int nbufs = 0;
static void *rw_buf = NULL;     /* kept for the next transfer */
static int rw_bufsize = 0;
static int rw_buf_used = 0;
/* clang-format off */
static int fs_thid[FS_MAXTHREADS] = {
	-1, -1, -1, -1, -1, -1, -1, -1,
	-1, -1, -1, -1, -1, -1, -1, -1,
	-1, -1, -1, -1, -1, -1, -1, -1,
	-1, -1, -1, -1, -1, -1, -1, -1,
};
/* clang-format on */

static int buf_evf;
static void *bufs[FS_MAXBUFS];
static int rdata[4];
static sceSifQueueData qd;
static sceSifServeData sd;
static u_int rpc_buf[FS_REQSIZE / sizeof(u_int)];

void *fs_reply_addr;            /* where the EE takes the completions */
int fs_mbx[FS_MAXFILES];        /* the message box of each open file, by the EE's descriptor */

/* Returns a transfer buffer and its size, waiting while FS_MAXBUFS are in use;
   NULL if there is no memory for one. */
static void *alloc_buffer(int *size)
{
	u_long bits;
	int state;
	void *buf;
	int bsize;
	int i;
	int j;

	WaitEventFlag(buf_evf, EVF_BUF_FREE, WEF_AND | WEF_CLEAR, &bits);
	CpuSuspendIntr(&state);
	if (rw_buf != NULL && rw_bufsize != 0 && !rw_buf_used) {
		buf = rw_buf;
		bsize = rw_bufsize;
		rw_buf_used = 1;
		nbufs++;
	} else {
		*size = 0;
		for (i = 0, bsize = FS_BUFSIZE; i < FS_BUFTRIES; i++, bsize /= 2) {
			buf = AllocSysMemory(ALLOC_LAST, bsize, NULL);
			if (buf != NULL) {
				nbufs++;
				if (rw_buf == NULL || rw_bufsize == 0) {
					rw_buf = buf;
					rw_bufsize = bsize;
					rw_buf_used = 1;
				}
				for (j = 0; j < FS_MAXBUFS; j++) {
					if (bufs[j] == NULL) {
						bufs[j] = buf;
						break;
					}
				}
				break;
			}
		}
		if (i == FS_BUFTRIES) {
			SetEventFlag(buf_evf, EVF_BUF_FREE);
			CpuResumeIntr(state);
			return NULL;
		}
	}
	*size = bsize;
	if (nbufs < FS_MAXBUFS) {
		SetEventFlag(buf_evf, EVF_BUF_FREE);
	}
	CpuResumeIntr(state);
	return buf;
}

static void free_buffer(void *buf)
{
	int state;
	int i;

	CpuSuspendIntr(&state);
	if (buf == rw_buf && buf != NULL) {
		rw_buf_used = 0;
		nbufs--;
		SetEventFlag(buf_evf, EVF_BUF_FREE);
		CpuResumeIntr(state);
		return;
	}
	if (FreeSysMemory(buf) == 0) {
		nbufs--;
		for (i = 0; i < FS_MAXBUFS; i++) {
			if (bufs[i] == buf) {
				bufs[i] = NULL;
				break;
			}
		}
		SetEventFlag(buf_evf, EVF_BUF_FREE);
	}
	CpuResumeIntr(state);
}

static void *alloc_request(void)
{
	int state;
	void *req;

	CpuSuspendIntr(&state);
	req = AllocSysMemory(ALLOC_LAST, FS_REQSIZE, NULL);
	CpuResumeIntr(state);
	return req;
}

static void free_request(void *req)
{
	int state;

	CpuSuspendIntr(&state);
	FreeSysMemory(req);
	CpuResumeIntr(state);
}

#define FS_REPLY_INIT(reply, req, op) \
    { \
        (reply).hdr.sema = (req)->hdr.sema; \
        (reply).hdr.fno = (op); \
        (reply).hdr.result = (req)->hdr.result; \
        (reply).hdr.rsize = (req)->hdr.rsize; \
    }

/* Pad a single return value to a quadword. */
#define FS_REPLY_PAD(reply) ((reply).reserved[0] = (reply).reserved[1] = (reply).reserved[2] = 0)

/* Keep the command and reply on the stack while the DMA uses them. */
#define FS_REPLY_SEND(reply, cmd, id) \
    { \
        (id) = sceSifSendCmd(FS_END_CMD, &(cmd), sizeof(cmd), &(reply), fs_reply_addr, sizeof(reply)); \
        while (sceSifDmaStat(id) >= 0) /* NOTE: bug: a full DMA queue loses the reply */ \
            ; \
    }

static int fs_open(void *data)
{
	fs_open_pkt *pkt = data;
	sceSifCmdHdr cmd;
	fs_reply r;
	int fd;
	int id;

	if (fileio_debug > 0) {
		printf("open name %s flag 0x%x mode 0x%x\n", pkt->name, pkt->flag, pkt->mode);
	}
	fd = open(pkt->name, pkt->flag, pkt->mode);
	FS_REPLY_INIT(r, pkt, FS_OPEN);
	r.ret = fd;
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	return fd;
}

static void fs_close(void *data)
{
	fs_close_pkt *pkt = data;
	sceSifCmdHdr cmd;
	fs_reply r;
	int id;

	if (fileio_debug > 0) {
		printf("close fd = %d\n", pkt->fd);
	}
	FS_REPLY_INIT(r, pkt, FS_CLOSE);
	r.ret = close(pkt->fd);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
}

static void fs_lseek(fs_lseek_pkt *pkt)
{
	sceSifCmdHdr cmd;
	fs_reply r;
	int id;

	FS_REPLY_INIT(r, pkt, FS_LSEEK);
	r.ret = lseek(pkt->fd, pkt->offset, pkt->whence);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
}

/*
 * Reads into the EE's buffer: what lies on 64-byte boundaries goes by DMA
 * through a transfer buffer, the head and the tail around it in the completion.
 */
static void fs_read(void *data)
{
	sceSifDmaData dma;
	sceSifCmdHdr cmd;
	fs_read_reply r;
	int bsize;
	int state;
	void *buf;
	int fd;
	int nbyte;
	u_int dest;
	u_int end;
	int head;
	u_int mid;
	int mid_size;
	int tail;
	u_char *head_dest;
	u_char *tail_dest;
	int total;
	int n;
	int len;
	int aligned;
	int blocks;
	u_char *src;
	u_int dma_id;
	u_int id;
	int i;
	fs_read_pkt *pkt = data;

	n = 0;
	buf = alloc_buffer(&bsize);
	if (buf == NULL) {
		Kprintf("Error:Cannot alloc r/w buffer\n");
		n = -ENOMEM;
		tail = 0;
		head = 0;
		total = 0;
		tail_dest = NULL;
		head_dest = NULL;
	} else {
		nbyte = pkt->nbyte;
		fd = pkt->fd;
		dest = (u_int)pkt->buf;
		total = 0;
		if (nbyte < FS_DMA_ALIGN) {
			head = nbyte;
			mid = 0;
			mid_size = 0;
			tail = 0;
			head_dest = (u_char *)dest;
			tail_dest = NULL;
		} else {
			if ((dest & (FS_DMA_ALIGN - 1)) == 0) {
				head = 0;
			} else {
				head = FS_DMA_BASE(dest) + FS_DMA_ALIGN - dest;
			}
			head_dest = (u_char *)dest;
			mid = dest + head;
			end = dest + nbyte;
			mid_size = FS_DMA_BASE(end) - mid;
			tail_dest = (u_char *)(mid + mid_size);
			tail = end - (u_int)tail_dest; /* NOTE: bug: EE copies unread tail on early EOF */
		}
		dma_id = 0;
		if (head > 0) {
			n = read(fd, r.tail.head, head);
			if (head != n) {
				if (n > 0) {
					head = n;
				} else {
					head = 0;
				}
				total += head;
				goto done;
			}
			total += n;
		}
		while (mid_size > 0) {
			len = bsize < mid_size ? bsize : mid_size;
			while (sceSifDmaStat(dma_id) >= 0)
				;
			n = read(fd, buf, len);
			if (len != n) {
				if (n > 0) {
					/* the whole blocks of what was read go by DMA, the rest in the completion */
					blocks = n / FS_DMA_ALIGN;
					tail = n % FS_DMA_ALIGN;
					aligned = blocks * FS_DMA_ALIGN;
					tail_dest = (u_char *)(mid + aligned);
					src = buf;
					for (i = 0; i < tail; i++) {
						r.tail.tail[i] = src[aligned + i];
					}
					if (aligned != 0) {
						dma.data = (u_int)buf;
						dma.addr = mid;
						dma.size = aligned;
						dma.mode = 0;
						CpuSuspendIntr(&state);
						sceSifSetDma(&dma, 1); /* NOTE: bug: counts failed DMA */
						CpuResumeIntr(state);
					}
					total += n;
				}
				goto done;
			}
			dma.data = (u_int)buf;
			dma.addr = mid;
			dma.size = n;
			dma.mode = 0;
			CpuSuspendIntr(&state);
			dma_id = sceSifSetDma(&dma, 1); /* NOTE: bug: counts failed DMA */
			total += n;
			mid_size -= n;
			CpuResumeIntr(state);
			mid += n;
		}
		if (tail > 0) {
			n = read(fd, r.tail.tail, tail);
			if (tail != n) {
				if (n > 0) {
					tail = n;
				} else {
					tail = 0;
				}
			}
			total += tail;
		}
	}
done:
	r.tail.head_dest = head_dest;
	r.tail.tail_dest = tail_dest;
	r.tail.head_size = head;
	r.tail.tail_size = tail;
	FS_REPLY_INIT(r, pkt, FS_READ);
	if (n >= 0) {
		r.ret = total;
	} else {
		r.ret = n;
	}
	FS_REPLY_SEND(r, cmd, id);
	free_buffer(buf);
}

/*
 * Writes from the EE's buffer: the head comes in the request, the rest is
 * fetched through a transfer buffer.
 */
static void fs_write(void *data)
{
	fs_reply r;
	sceSifReceiveData rd;
	sceSifCmdHdr cmd;
	int bsize;
	void *buf;
	int fd;
	int n = 0;
	int left;
	int head;
	int len;
	u_char *src;
	int total;
	int id;
	fs_write_pkt *pkt = data;

	buf = alloc_buffer(&bsize);
	if (buf == NULL) {
		Kprintf("Error:Cannot alloc r/w buffer\n");
		total = 0;
		n = -ENOMEM;
	} else {
		left = pkt->nbyte;
		head = pkt->head;
		fd = pkt->fd;
		total = 0;
		if (head > 0) {
			n = write(fd, pkt->data, head);
			if (n != head) {
				if (n > 0) {
					total = n;
				}
				goto done;
			}
			total = n;
		}
		left -= head;
		src = (u_char *)pkt->buf + head;
		while (left != 0) {
			len = bsize < left ? bsize : left;
			sceSifGetOtherData(&rd, src, buf, len, 0); /* NOTE: bug: writes stale data on failure */
			n = write(fd, buf, len);
			if (n != len) {
				if (n > 0) {
					total += n;
				}
				break;
			}
			total += n;
			left -= n;
			src += n;
		}
	}
done:
	FS_REPLY_INIT(r, pkt, FS_WRITE);
	r.ret = n < 0 ? n : total;
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_buffer(buf);
}

static void fs_ioctl(fs_ioctl_pkt *pkt)
{
	fs_buf_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_IOCTL);
	r.dest = pkt->buf;
	r.size = pkt->buflen;
	if (pkt->arglen == 0) {
		r.ret = ioctl(pkt->fd, pkt->request, NULL);
	} else {
		r.ret = ioctl(pkt->fd, pkt->request, pkt->arg);
	}
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_ioctl2(fs_ioctl_pkt *pkt)
{
	fs_buf_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_IOCTL2);
	r.dest = pkt->buf;
	r.size = pkt->buflen; /* NOTE: bug: EE copies the buffer even on error */
	if (pkt->arglen == 0) {
		r.ret = ioctl2(pkt->fd, pkt->request, NULL, 0, r.buf, r.size);
	} else {
		r.ret = ioctl2(pkt->fd, pkt->request, pkt->arg, pkt->arglen, r.buf, r.size);
	}
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_remove(fs_name_pkt *pkt)
{
	fs_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_REMOVE);
	r.ret = remove(pkt->name);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_mkdir(fs_mkdir_pkt *pkt)
{
	fs_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_MKDIR);
	r.ret = mkdir(pkt->name, pkt->flag);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_rmdir(fs_name_pkt *pkt)
{
	fs_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_RMDIR);
	r.ret = rmdir(pkt->name);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_format(fs_format_pkt *pkt)
{
	fs_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_FORMAT);
	r.ret = format(pkt->path, pkt->blockdev, pkt->arg, pkt->arglen);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_adddrv(fs_adddrv_pkt *pkt)
{
	fs_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_ADDDRV);
	r.ret = AddDrv(pkt->device);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_deldrv(fs_name_pkt *pkt)
{
	fs_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_DELDRV);
	r.ret = DelDrv(pkt->name);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_dopen(fs_name_pkt *pkt)
{
	fs_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_DOPEN);
	r.ret = dopen(pkt->name);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_dclose(fs_close_pkt *pkt)
{
	fs_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_DCLOSE);
	r.ret = dclose(pkt->fd);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_dread(fs_read_pkt *pkt)
{
	fs_stat_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_DREAD);
	r.ret = dread(pkt->fd, &r.u.dirent); /* NOTE: bug: EE copies the entry even on error or end of directory */
	r.dest = pkt->buf;
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_getstat(fs_getstat_pkt *pkt)
{
	fs_stat_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_GETSTAT);
	r.ret = getstat(pkt->name, &r.u.stat); /* NOTE: bug: EE copies the stat even on error */
	r.dest = pkt->buf;
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_chstat(fs_chstat_pkt *pkt)
{
	fs_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_CHSTAT);
	r.ret = chstat(pkt->name, &pkt->stat, pkt->cbit);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_rename(fs_name2_pkt *pkt)
{
	fs_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_RENAME);
	r.ret = rename(pkt->oldname, pkt->newname);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_chdir(fs_name_pkt *pkt)
{
	fs_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_CHDIR);
	r.ret = chdir(pkt->name);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_sync(fs_sync_pkt *pkt)
{
	fs_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_SYNC);
	r.ret = sync(pkt->name, pkt->flag);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_mount(fs_mount_pkt *pkt)
{
	fs_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_MOUNT);
	r.ret = mount(pkt->fsdev, pkt->blockdev, pkt->flag, pkt->arg, pkt->arglen);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_umount(fs_name_pkt *pkt)
{
	fs_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_UMOUNT);
	r.ret = umount(pkt->name);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_lseek64(fs_lseek64_pkt *pkt)
{
	fs_reply64 r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_LSEEK64);
	r.ret = lseek64(pkt->fd, pkt->offset, pkt->whence);
	r.reserved[0] = r.reserved[1] = 0;
	FS_REPLY_SEND(r, cmd, id);
}

static void fs_devctl(fs_devctl_pkt *pkt)
{
	fs_buf_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_DEVCTL);
	r.dest = pkt->buf;
	r.size = pkt->buflen; /* NOTE: bug: EE copies the buffer even on error */
	if (pkt->arglen == 0) {
		r.ret = devctl(pkt->name, pkt->cmd, NULL, 0, r.buf, r.size);
	} else {
		r.ret = devctl(pkt->name, pkt->cmd, pkt->arg, pkt->arglen, r.buf, r.size);
	}
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_symlink(fs_name2_pkt *pkt)
{
	fs_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_SYMLINK);
	r.ret = symlink(pkt->oldname, pkt->newname);
	FS_REPLY_PAD(r);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

static void fs_readlink(fs_readlink_pkt *pkt)
{
	fs_buf_reply r;
	sceSifCmdHdr cmd;
	int id;

	FS_REPLY_INIT(r, pkt, FS_READLINK);
	r.dest = pkt->buf;
	r.size = pkt->bufsize; /* NOTE: bug: EE copies the full size even on a short read or error */
	r.ret = readlink(pkt->name, r.buf, r.size);
	FS_REPLY_SEND(r, cmd, id);
	free_request(pkt);
	ExitThread();
}

/* The thread of an open file: opens it, then runs its requests until it is closed. */
static void file_thread(fs_msg *req)
{
	int mbxid;
	int fd;
	MsgPacket *pkt;
	fs_msg *msg;

	mbxid = req->mbxid;
	fd = fs_open(&req->pkt.open);
	free_request(req);
	if (fd >= 0) {
		while (1) {
			ReceiveMbx(&pkt, mbxid); /* NOTE: bug: uses a stale or unset packet on failure */
			msg = (fs_msg *)pkt;
			if (fileio_debug > 0) {
				printf("ReceiveMbx mbxid= %08x fno= %d addr %08x\n", mbxid, msg->fno, msg);
			}
			switch (msg->fno) {
			case FS_READ:
				fs_read(&msg->pkt.read);
				break;
			case FS_WRITE:
				fs_write(&msg->pkt.write);
				break;
			case FS_LSEEK:
				fs_lseek(&msg->pkt.lseek);
				break;
			case FS_LSEEK64:
				fs_lseek64(&msg->pkt.lseek64);
				break;
			case FS_CLOSE:
				fs_close(&msg->pkt.close);
				free_request(msg);
				goto end;
			}
			free_request(msg);
		}
	}
end:
	DeleteMbx(mbxid);
	ExitThread();
}

/* the entry of the thread that runs a request */
static void (*fs_thread_entry(int fno))()
{
	switch (fno) {
	case FS_OPEN:
		return file_thread;
	case FS_IOCTL:
		return fs_ioctl;
	case FS_REMOVE:
		return fs_remove;
	case FS_MKDIR:
		return fs_mkdir;
	case FS_RMDIR:
		return fs_rmdir;
	case FS_DOPEN:
		return fs_dopen;
	case FS_DCLOSE:
		return fs_dclose;
	case FS_DREAD:
		return fs_dread;
	case FS_GETSTAT:
		return fs_getstat;
	case FS_CHSTAT:
		return fs_chstat;
	case FS_FORMAT:
		return fs_format;
	case FS_ADDDRV:
		return fs_adddrv;
	case FS_DELDRV:
		return fs_deldrv;
	case FS_RENAME:
		return fs_rename;
	case FS_CHDIR:
		return fs_chdir;
	case FS_SYNC:
		return fs_sync;
	case FS_MOUNT:
		return fs_mount;
	case FS_UMOUNT:
		return fs_umount;
	case FS_DEVCTL:
		return fs_devctl;
	case FS_SYMLINK:
		return fs_symlink;
	case FS_READLINK:
		return fs_readlink;
	case FS_IOCTL2:
		return fs_ioctl2;
	default:
		printf("sce_fileio: unrecognized code %x\n", fno);
		return NULL;
	}
}

/*
 * FS_INIT returns the library version. For other requests the RPC returns
 * 1 on acceptance or -1 on failure. An open starts a file thread. Reads,
 * writes, seeks and close go to its message box.
 */
static void *fileio_rpc(u_int fno, void *data, int size)
{
	struct ThreadParam param;
	struct MbxParam mbx;
	struct ThreadInfo info;
	void *req;
	fs_msg *msg;
	int slot;
	int fds;
	int i;
	int thid;

	rdata[0] = 1;
	if (fno == FS_INIT) {
		fs_reply_addr = *(void **)data;
		rdata[0] = *(int *)&__ps2_libinfo__[12];   /* the version, which the EE's library checks */
		return rdata;
	}
	for (i = 0, slot = -1; i < FS_MAXTHREADS; i++) {
		if (fs_thid[i] != -1) {
			ReferThreadStatus(fs_thid[i], &info);
			if (info.status == THS_DORMANT) {
				DeleteThread(fs_thid[i]);
				slot = i;
				fs_thid[i] = -1;
			}
		} else {
			slot = i;
		}
	}
	if (slot == -1) { /* NOTE: bug: even close needs a free thread slot */
		printf("fileio: Thread alloc fail\n");
		rdata[0] = -1;
	} else {
		req = alloc_request();
		if (req == NULL) {
			goto fail;
		}
		switch (fno) {
		case FS_OPEN:
			msg = req;
			memcpy(&msg->pkt, data, size);
			mbx.attr = MBA_THFIFO | MBA_MSFIFO;
			mbx.option = 0xff;
			msg->mbxid = CreateMbx(&mbx); /* NOTE: bug: left behind if the file's thread does not start */
			if (msg->mbxid < 0) {
				goto fail_free;
			}
			fds = ((fs_open_pkt *)data)->slot;
			if (fileio_debug > 0) {
				printf("SCE_OPEN: ee_fds= %d mbxid= %08x\n", fds, msg->mbxid);
			}
			fs_mbx[fds] = msg->mbxid; /* NOTE: bug: unchecked slot from the EE */
			msg->fno = fno;
			break;
		case FS_CLOSE:
		case FS_READ:
		case FS_WRITE:
		case FS_LSEEK:
		case FS_LSEEK64:
			msg = req;
			memcpy(&msg->pkt, data, size);
			if (fno == FS_CLOSE) {
				fds = ((fs_close_pkt *)data)->slot;
			} else if (fno == FS_READ) {
				fds = ((fs_read_pkt *)data)->slot;
			} else if (fno == FS_WRITE) {
				fds = ((fs_write_pkt *)data)->slot;
			} else if (fno == FS_LSEEK) {
				fds = ((fs_lseek_pkt *)data)->slot;
			} else if (fno == FS_LSEEK64) {
				fds = ((fs_lseek64_pkt *)data)->slot;
			} else {
				fds = 0; /* redundant as written */
			}
			msg->mbxid = fs_mbx[fds]; /* NOTE: bug: unchecked slot from the EE */
			msg->fno = fno;
			msg->msg.msgPriority = 0;
			fs_thid[slot] = -1; /* redundant as written */
			if (fileio_debug > 0) {
				printf("SendMbx ee_fds= %d mbxid= %08x fno= %d addr= %08x\n", fds, msg->mbxid, fno,
				    msg);
			}
			if (SendMbx(msg->mbxid, &msg->msg) != 0) {
				goto fail_free;
			}
			return rdata;
		default:
			memcpy(req, data, size);
			break;
		}
		param.attr = TH_C;
		param.entry = fs_thread_entry(fno);
		param.initPriority = FILEIO_PRIO;
		param.stackSize = FS_THREAD_STACK;
		param.option = 0;
		if (param.entry == NULL) {
			goto fail_free;
		}
		thid = CreateThread(&param);
		if (thid < 0) {
			goto fail_free;
		}
		fs_thid[slot] = thid;
		if (StartThread(thid, (u_long)req) < 0) {
			goto fail_free;
		}
	}
	return rdata;

fail_free:
	free_request(req);
fail:
	rdata[0] = -1;
	return rdata;
}

/* Tells the EE each time the power button is pressed, through FS_INTR_CMD. */
static void poweroff_thread(void)
{
	sceSifCmdHdr cmd;
	int evf;
	u_long bits;
	int id;

	while (devctl("cdrom0:", CDIOC_GETINTREVENTFLG, NULL, 0, &evf, sizeof(evf)) < 0) {
		if (fileio_debug > 0) {
			printf("FILEIO:PowerOff event flag get fail\n");
		}
		DelayThread(POWEROFF_RETRY);
	}
	while (1) {
		ClearEventFlag(evf, ~CDEVF_POWEROFF);
		WaitEventFlag(evf, CDEVF_POWEROFF, WEF_AND, &bits);
		id = sceSifSendCmd(FS_INTR_CMD, &cmd, sizeof(cmd), NULL, NULL, 0); /* NOTE: bug: no retry on failure */
		while (sceSifDmaStat(id) >= 0)
			;
	}
}

int fileio_main(void)
{
	struct EventFlagParam efp;
	struct ThreadParam param;
	struct ThreadInfo info;

	if (!sceSifCheckInit()) {
		sceSifInit();
	}
	printf("Multi Threaded Fileio module.(99/11/15) \n");
	sceSifInitRpc(0);
	efp.attr = EA_MULTI;
	efp.initPattern = 0;
	efp.option = 0;
	buf_evf = CreateEventFlag(&efp);
	SetEventFlag(buf_evf, EVF_BUF_FREE);
	ReferThreadStatus(TH_SELF, &info);
	param.attr = TH_C;
	param.entry = poweroff_thread;
	param.stackSize = POWEROFF_STACK;
	param.option = 0;
	param.initPriority = info.initPriority;
	StartThread(CreateThread(&param), 0); /* NOTE: bug: a failed CreateThread passes an error as a thread id */
	sceSifSetRpcQueue(&qd, GetThreadId());
	sceSifRegisterRpc(&sd, FS_SERVER, fileio_rpc, rpc_buf, NULL, NULL, &qd);
	sceSifRpcLoop(&qd);
	return 0;
}
