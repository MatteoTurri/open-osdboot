/* libkernl 2340: the TTY of the debugger, over the DECI2 TTY protocol. Output
 * goes out one packet at a time; input is queued by the protocol handler. */

#include <eekernel.h>
#include <deci2.h>
#include "libkernl_internal.h"

#define PROTO_ETTYP         0x0210
#define NODE_EE             'E'
#define NODE_HOST           'H'

#define TTY_MAXLEN          0x100
#define TTY_BUFSIZE         0x140

typedef struct {
	sceDeci2Hdr deci2;
	u_int reserved;
} tty_hdr;

typedef struct {
	int size;
	volatile int count;
	u_char *rp;
	u_char *wp;
	u_char buf[0];
} tty_queue;

typedef struct {
	volatile int socket;
	volatile int wlen; /* bytes left to send */
	volatile int rlen; /* bytes received in the current packet */
	volatile int busy;
	u_char *wbuf;
	u_char *rbuf;
	tty_queue *q;
} tty_info;

static u_char tty_qbuf[sizeof(tty_queue) + TTY_MAXLEN] __attribute__((aligned(64)));
static tty_info tinfo;
static u_char wbuf[TTY_BUFSIZE] __attribute__((aligned(64)));
static u_char rbuf[TTY_BUFSIZE] __attribute__((aligned(64)));

static tty_queue *QueueInit(int size)
{
	tty_queue *q = (tty_queue *)tty_qbuf;

	q->size = size;
	q->count = 0;
	q->rp = q->wp = q->buf;
	return q;
}

static void QueuePeekWriteDone(tty_queue *q)
{
	q->count++; /* NOTE: bug: a full queue overwrites unread input and keeps counting */
	if (++q->wp == &q->buf[q->size]) {
		q->wp = q->buf;
	}
}

static void QueuePeekReadDone(tty_queue *q)
{
	q->count--;
	if (++q->rp == &q->buf[q->size]) {
		q->rp = q->buf;
	}
}

static void sceTtyHandler(int event, int param, void *opt)
{
	tty_info *ti = opt;
	tty_hdr *hdr;
	int rlen, wlen;

	switch (event) {
	case DECI2_READ:
	case DECI2_READDONE:
		if (param != 0) {
			if (ti->rlen + param > sizeof(rbuf)) { /* NOTE: bug: the receive can still overrun rbuf */
				kprintf("TTY: packet size larger than expect\n");
			}
			rlen = sceDeci2ExRecv(ti->socket, ti->rbuf + ti->rlen, param);
			if (rlen < 0) {
				kprintf("TTY: receive error");
			}
			ti->rlen += rlen; /* NOTE: bug: a receive error reduces the byte count */
		} else {
			hdr = (tty_hdr *)ti->rbuf;
			for (rlen = sizeof(tty_hdr); rlen < hdr->deci2.length; rlen++) {
				*ti->q->wp = ti->rbuf[rlen];
				QueuePeekWriteDone(ti->q);
			}
			ti->rlen = 0;
		}
		break;
	case DECI2_WRITE:
		wlen = sceDeci2ExSend(ti->socket, ti->wbuf, ti->wlen);
		if (wlen < 0) {
			kprintf("TTY: send err %d\n", wlen);
			ti->busy = 0;
			break;
		}
		ti->wbuf += wlen;
		ti->wlen -= wlen;
		break;
	case DECI2_WRITEDONE:
		if (ti->wlen) {
			kprintf("TTY: err ti->wlen=%08x\n", ti->wlen);
		}
		ti->busy = 0;
		break;
	}
}

/* Sends one packet and returns the input byte count, excluding inserted carriage returns. */
int sceTtyWrite(const char *buf, int size)
{
	tty_hdr *hdr;
	u_char *out;
	int written = 0;
	int pktlen = 0;

	if (tinfo.busy) {
		return -1;
	}
	DI();
	tinfo.busy = 1;
	hdr = UNCACHED(wbuf);
	tinfo.wbuf = (u_char *)hdr;
	out = (u_char *)(hdr + 1);
	while (size-- != 0) {
		if (*buf == '\n') {
			*out++ = '\r';
			if (++pktlen >= TTY_MAXLEN) { /* NOTE: bug: retrying the newline sends a second CR */
				break;
			}
		}
		*out++ = *buf++;
		pktlen++;
		written++;
		if (pktlen >= TTY_MAXLEN) {
			break;
		}
	}
	tinfo.wlen = pktlen + sizeof(tty_hdr);
	hdr->deci2.length = tinfo.wlen;
	if (sceDeci2ReqSend(tinfo.socket, hdr->deci2.destination) < 0) {
		tinfo.busy = 0;
		EI();
		return -1;
	}
	while (tinfo.busy) {
		sceDeci2Poll(tinfo.socket);
	}
	EI();
	return written; /* NOTE: bug: a send error in the handler still counts as success */
}

int sceTtyRead(char *buf, int size)
{
	int i;

	for (i = 0; i < size; i++) {
		while (tinfo.q->count == 0) {
		}
		buf[i] = *tinfo.q->rp;
		QueuePeekReadDone(tinfo.q);
		if (buf[i] == '\n' || buf[i] == '\r') {
			return i + 1;
		}
	}
	return i;
}

int sceTtyInit(void)
{
	tty_info *ti = &tinfo;
	tty_hdr *hdr;

	FlushCache(WRITEBACK_DCACHE);
	ti->socket = sceDeci2Open(PROTO_ETTYP, ti, sceTtyHandler);
	if (ti->socket < 0) {
		return 0;
	}
	ti->busy = 0;
	ti->wlen = 0;
	ti->rlen = 0;
	ti->rbuf = UNCACHED(rbuf);
	hdr = UNCACHED(wbuf);
	ti->wbuf = (u_char *)hdr;
	hdr->deci2.protocol = PROTO_ETTYP;
	hdr->deci2.source = NODE_EE;
	hdr->deci2.destination = NODE_HOST;
	hdr->deci2.reserved = 0;
	hdr->reserved = 0;
	ti->q = QueueInit(TTY_MAXLEN);
	return 1;
}
