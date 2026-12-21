/* libusbkb 2340: USB keyboards, through the usbkeybd RPC server on the IOP. The
 * requests are asynchronous: sceUsbKbSync() collects the result of the last
 * one. Key repeat is timed by a vblank handler. */

#include <eekernel.h>
#include <sifrpc.h>
#include <stdio.h>
#include <stdlib.h>
#include <libusbkb.h>

static char __ps2_libinfo__[16] = "PsIIlibusbkb2340";

#define USBKB_SERVER        0x80000211

enum {
	USBKB_CMD_NONE,
	USBKB_CMD_GETINFO,
	USBKB_CMD_READ,
	USBKB_CMD_GETLOCATION,
	USBKB_CMD_SETLEDSTATUS,
	USBKB_CMD_SETLEDMODE,
	USBKB_CMD_CLEARRBUF
};

#define USBKB_PORTS         7
#define USBKB_READ_ERROR    0xff
#define USBKB_RAW_CODES     256

/* Round each keyboard RPC buffer size up to whole quadwords. */
#define USBKB_RPC_SIZE(size) (((size) + 15) & ~15)

typedef struct {
	u_char no;
	u_char value; /* LED bits or LED mode */
} usbkb_request;

typedef struct {
	u_char max_connect;
	u_char now_connect;
} usbkb_info_header;

typedef struct {
	u_char led;
	u_char len; /* byte count including mkey and the reserved byte */
	u_char mkey;
	u_char reserved; /* unused, but part of the layout */
} usbkb_report_header;

#define USBKB_KEYBUF        4
#define USBKB_KEYPAD_KEYS   21

enum {
	REP_OFF,
	REP_START, /* waiting for the first repeat */
	REP_ON
};

/* key repeat and the queue of keys of one keyboard */
typedef struct {
	int rep_state;
	int rep_count; /* vblanks since the last reset */
	int rep_start;
	int rep_interval;
	u_short rep_key;
	u_short buf[USBKB_KEYBUF];
	int wp;
	int rp;
	int len;
} usbkb_keyq;

typedef struct {
	int led_mode; /* unused, but part of the layout */
	int code_type;
	int arrange;
	int read_mode;
	usbkb_keyq q;
} usbkb_unit;

typedef struct {
	int max_connect;
	usbkb_unit *unit;
	USBKBDATA_t last; /* NOTE: bug: all keyboards share the previous report */
	int cmd;
	int no;
	void *result;
	int intc_id;
	int sema;
} usbkb_state;

typedef struct {
	u_char raw;
	u_short code;
} usbkb_keypad;

typedef union {
	usbkb_request request;
	u_char bytes[64]; /* one cache line */
} usbkb_sendbuf;

#define USBKB_INFO_SIZE (sizeof(usbkb_info_header) + USBKB_MAX_STATUS)
#define USBKB_REPORT_SIZE (sizeof(usbkb_report_header) + USBKB_MAX_KEYCODES)

typedef union {
	usbkb_info_header info;
	usbkb_report_header report;
	usbkb_request echo;
	u_char bytes[USBKB_RPC_SIZE(USBKB_INFO_SIZE)];
} usbkb_reply;

typedef int (*usbkb_recv_handler)(void);

static usbkb_state usbkb __attribute__((aligned(64)));
static sceSifClientData usbkb_cd;
static usbkb_sendbuf usbkb_sbuf __attribute__((aligned(64)));
static usbkb_reply usbkb_rbuf __attribute__((aligned(64)));
extern usbkb_recv_handler usbkb_recv_func[];
extern const u_short usbkb_map_101[2][USBKB_RAW_CODES];
extern const u_short usbkb_map_106[2][USBKB_RAW_CODES];
extern const u_short usbkb_map_106_kana[2][USBKB_RAW_CODES];
extern const usbkb_keypad usbkb_keypad_tab[2][USBKB_KEYPAD_KEYS];

static int usbkb_recv(void);
static void usbkb_end_func(void *data);
static int usbkb_vblank_handler(int cause);
static u_short usbkb_keypad_code(u_char led, u_char raw);
static int usbkb_clear_keybuf(int no);
static int usbkb_put_key(int no, u_short key);
static int usbkb_get_key(int no, u_short *key);
static int usbkb_conv_keys(int no, u_char mkey, u_char led, int len, u_short *src, u_short *dst);

int sceUsbKbInit(int *max_connect)
{
	USBKBINFO_t info;
	struct SemaParam sp;
	int result;
	u_int i;

	sceSifInitRpc(0);
	while (1) {
		if (sceSifBindRpc(&usbkb_cd, USBKB_SERVER, 0) < 0) {
			printf("libusbkb : bind errr\n");
			return USBKB_NG;
		}
		if (usbkb_cd.serve != NULL) {
			break;
		}
		i = 0x10000; /* delay before retrying the bind */
		while (i--)
			;
	}
	sp.initCount = 1;
	sp.maxCount = 1;
	usbkb.sema = CreateSema(&sp);
	if (usbkb.sema == -1) {
		printf("libusbkb : CreateSema Error\n");
		return USBKB_NG;
	}
	if (sceUsbKbGetInfo(&info) != USBKB_OK) { /* NOTE: bug: init failures from here leak the semaphore */
		return USBKB_NG;
	}
	sceUsbKbSync(USBKB_WAIT, &result);
	if (result != USBKB_OK) {
		return USBKB_NG;
	}
	if (info.max_connect <= 0) {
		return USBKB_NG;
	}
	usbkb.max_connect = info.max_connect;
	*max_connect = info.max_connect;
	usbkb.unit = malloc(info.max_connect * sizeof(usbkb_unit));
	if (usbkb.unit == NULL) {
		return USBKB_NG;
	}
	for (i = 0; i < info.max_connect; i++) {
		usbkb.unit[i].led_mode = USBKB_LED_MODE_AUTO1;
		usbkb.unit[i].code_type = USBKB_CODETYPE_ASCII;
		usbkb.unit[i].arrange = USBKB_ARRANGEMENT_106;
		usbkb.unit[i].read_mode = USBKB_RMODE_INPUTCHAR;
		usbkb.unit[i].q.rep_state = REP_OFF;
		usbkb.unit[i].q.rep_count = 0;
		usbkb.unit[i].q.rep_start = 0;
		usbkb.unit[i].q.rep_interval = 0;
		usbkb.unit[i].q.rep_key = USBKEYC_NO_EVENT;
		usbkb.unit[i].q.wp = 0;
		usbkb.unit[i].q.rp = 0;
		usbkb.unit[i].q.len = 0;
	}
	usbkb.last.len = 0;
	DisableIntc(INTC_VBLANK_E);
	usbkb.intc_id = AddIntcHandler(INTC_VBLANK_E, usbkb_vblank_handler, -1);
	if (usbkb.intc_id < 0) { /* NOTE: bug: leaves VBLANK_E disabled and the units allocated */
		return USBKB_NG;
	}
	EnableIntc(INTC_VBLANK_E);
	return USBKB_OK;
}

int sceUsbKbEnd(void)
{
	int err = 0;
	int ret;

	DisableIntc(INTC_VBLANK_E);
	ret = RemoveIntcHandler(INTC_VBLANK_E, usbkb.intc_id);
	if (ret < 0) {
		err = 1;
		printf("libusbkb.a : RemoveIntcHandler() --> error\n");
	}
	if (ret > 0) {
		EnableIntc(INTC_VBLANK_E);
	}
	free(usbkb.unit);
	if (DeleteSema(usbkb.sema) < 0) {
		err++;
		printf("libusbkb.a : DeleteSema() --> error\n");
	}
	if (err != 0) {
		return USBKB_NG;
	}
	return USBKB_OK;
}

#define USBKB_CHECK_NO(no) \
    { \
        if ((no) >= usbkb.max_connect) { /* NOTE: bug: accepts negative signed indices */ \
            return USBKB_E_PAR1; \
        } \
    }

/* The completion callback releases the semaphore when the IOP replies. */
#define USBKB_CALL(cmd, size, name) \
    { \
        int ret; \
        \
        WaitSema(usbkb.sema); \
        ret = sceSifCallRpc(&usbkb_cd, cmd, SIF_RPCM_NOWAIT, &usbkb_sbuf, USBKB_RPC_SIZE(sizeof(usbkb_request)), \
            &usbkb_rbuf, USBKB_RPC_SIZE(size), usbkb_end_func, NULL); \
        if (ret != 0) { \
            printf(name ": sceSifCallRpc -> %d\n", ret); \
            return USBKB_E_SIF; /* NOTE: bug: a failed call leaves the semaphore locked */ \
        } \
    }

int sceUsbKbGetInfo(USBKBINFO_t *info)
{
	USBKB_CALL(USBKB_CMD_GETINFO, USBKB_INFO_SIZE, "sceUsbKbGetInfo");
	usbkb.cmd = USBKB_CMD_GETINFO;
	usbkb.result = info;
	return USBKB_OK;
}

int sceUsbKbRead(u_int no, USBKBDATA_t *data)
{
	USBKB_CHECK_NO(no);
	usbkb_sbuf.request.no = no;
	USBKB_CALL(USBKB_CMD_READ, USBKB_REPORT_SIZE, "sceUsbKbRead");
	usbkb.cmd = USBKB_CMD_READ;
	usbkb.no = no;
	usbkb.result = data;
	return USBKB_OK;
}

int sceUsbKbGetLocation(int no, u_char *location)
{
	USBKB_CHECK_NO(no);
	usbkb_sbuf.request.no = no;
	USBKB_CALL(USBKB_CMD_GETLOCATION, USBKB_PORTS, "sceUsbKbGetLocation");
	usbkb.cmd = USBKB_CMD_GETLOCATION;
	usbkb.no = no;
	usbkb.result = location;
	return USBKB_OK;
}

int sceUsbKbSetLEDStatus(int no, u_char led)
{
	USBKB_CHECK_NO(no);
	usbkb_sbuf.request.no = no;
	usbkb_sbuf.request.value = led;
	USBKB_CALL(USBKB_CMD_SETLEDSTATUS, sizeof(usbkb_request), "sceUsbKbSetLEDStatus");
	usbkb.cmd = USBKB_CMD_SETLEDSTATUS;
	usbkb.no = no;
	usbkb.result = NULL;
	return USBKB_OK;
}

int sceUsbKbSetLEDMode(int no, int mode)
{
	USBKB_CHECK_NO(no);
	if (mode < USBKB_LED_MODE_MANUAL || mode > USBKB_LED_MODE_AUTO2) {
		return USBKB_E_PAR2;
	}
	usbkb.unit[no].led_mode = mode;
	usbkb_sbuf.request.no = no;
	usbkb_sbuf.request.value = mode;
	USBKB_CALL(USBKB_CMD_SETLEDMODE, sizeof(usbkb_request), "sceUsbKbSetLEDMode");
	usbkb.cmd = USBKB_CMD_SETLEDMODE;
	usbkb.no = no;
	usbkb.result = NULL;
	return USBKB_OK;
}

/* Sets the initial delay and repeat period in vblanks. */
int sceUsbKbSetRepeat(int no, int sta_time, int interval)
{
	if (sta_time < 0) {
		return USBKB_E_PAR1;
	}
	if (interval < 0) {
		return USBKB_E_PAR2;
	}
	usbkb.unit[no].q.rep_interval = interval; /* NOTE: bug: no bounds check on the keyboard index */
	usbkb.unit[no].q.rep_start = sta_time;
	usbkb.unit[no].q.rep_count = 0; /* NOTE: bug: a zero interval leaves REP_ON repeating on each read */
	return USBKB_OK;
}

int sceUsbKbSetCodeType(int no, int type)
{
	USBKB_CHECK_NO(no);
	if (type < USBKB_CODETYPE_RAW || type > USBKB_CODETYPE_ASCII) {
		return USBKB_E_PAR2;
	}
	usbkb.unit[no].code_type = type;
	return USBKB_OK;
}

int sceUsbKbSetArrangement(int no, int arrange)
{
	USBKB_CHECK_NO(no);
	if (arrange < USBKB_ARRANGEMENT_101 || arrange > USBKB_ARRANGEMENT_106_KANA) {
		return USBKB_E_PAR2;
	}
	usbkb.unit[no].arrange = arrange;
	return USBKB_OK;
}

int sceUsbKbSync(int mode, int *result)
{
	switch (mode) {
	case USBKB_WAIT:
		WaitSema(usbkb.sema);
		*result = usbkb_recv();
		SignalSema(usbkb.sema);
		return USBKB_DONE;
	case USBKB_NO_WAIT:
		if (sceSifCheckStatRpc(&usbkb_cd.rpcd) == 0) {
			*result = usbkb_recv();
			return USBKB_DONE;
		}
		return USBKB_EXEC;
	}
	return USBKB_E_PAR1;
}

static void usbkb_end_func(void *data)
{
	iSignalSema(usbkb.sema);
}

static int usbkb_recv(void)
{
	int ret = USBKB_OK;

	if (usbkb.cmd >= USBKB_CMD_GETINFO && usbkb.cmd <= USBKB_CMD_SETLEDMODE) {
		ret = usbkb_recv_func[usbkb.cmd]();
	}
	usbkb.cmd = USBKB_CMD_NONE;
	usbkb.result = NULL;
	return ret;
}

static int usbkb_recv_info(void)
{
	USBKBINFO_t *info = usbkb.result;
	usbkb_reply *buf = &usbkb_rbuf;
	u_char *bytes = buf->bytes;
	int i;

	info->max_connect = buf->info.max_connect;
	info->now_connect = buf->info.now_connect;
	for (i = 0; i < info->max_connect; i++) {
		info->status[i] = bytes[sizeof(usbkb_info_header) + i];
	}
	return USBKB_OK;
}

#define USBKB_RAW_KEY(bytes, i) ((bytes)[sizeof(usbkb_report_header) + (i)])

#define USBKB_COPY_KEYS(bytes, dst, i, j) \
    { \
        j = 0; \
        for (i = 0; i < (dst)->len; i++) { /* NOTE: bug: len counts two extra bytes as keys */ \
            if (USBKB_RAW_KEY(bytes, i) != USBKEYC_NO_EVENT) { \
                (dst)->keycode[j++] = USBKB_RAW_KEY(bytes, i); \
            } \
        } \
        (dst)->len = j; \
    }

#define USBKB_CONVERT(data) \
    usbkb_conv_keys(usbkb.no, (data)->mkey, (data)->led, (data)->len, (data)->keycode, (data)->keycode)

#define USBKB_REPEAT_ENABLED(q) ((q)->rep_start > 0 && (q)->rep_interval > 0)

/* Leave a release between repeats more than one vblank apart. */
#define USBKB_REPEAT(q) \
    { \
        usbkb_put_key(usbkb.no, (q)->rep_key); \
        if ((q)->rep_interval > 1) { \
            usbkb_put_key(usbkb.no, USBKEYC_NO_EVENT); \
        } \
    }

/* Returns all keys in packet mode. Character mode reports new presses
 * and releases, draining the repeat queue when no new report arrives. */
static int usbkb_recv_read(void)
{
	USBKBDATA_t *data = usbkb.result;
	usbkb_unit *u = &usbkb.unit[usbkb.no];
	usbkb_keyq *q = &u->q;
	usbkb_reply *buf = &usbkb_rbuf;
	u_char *bytes = buf->bytes;
	USBKBDATA_t cur;
	u_short conv[USBKB_MAX_KEYCODES];
	u_short key;
	u_char *s, *d;
	int i, j, n;

	if (buf->report.len == USBKB_READ_ERROR) {
		return USBKB_NG;
	}
	if (u->read_mode == USBKB_RMODE_PACKET) {
		data->led = buf->report.led;
		data->len = buf->report.len;
		data->mkey = buf->report.mkey;
		if (data->len == 0) {
			return USBKB_OK;
		}
		USBKB_COPY_KEYS(bytes, data, i, j);
		if (data->len == 0) {
			data->keycode[0] = USBKEYC_NO_EVENT;
			data->len = 1;
		}
		USBKB_CONVERT(data);
		return USBKB_OK;
	}

	switch (q->rep_state) {
	case REP_OFF:
		break;
	case REP_START:
		if (q->rep_count < q->rep_start) {
			break;
		}
		q->rep_count = 0; /* redundant as written */
		usbkb_clear_keybuf(usbkb.no);
		if (q->rep_start > 1) {
			usbkb_put_key(usbkb.no, USBKEYC_NO_EVENT);
		}
		USBKB_REPEAT(q);
		q->rep_state = REP_ON;
		break;
	case REP_ON:
		if (q->rep_count < q->rep_interval) {
			break;
		}
		q->rep_count = 0;
		USBKB_REPEAT(q);
		break;
	}

	if (buf->report.len == 0) {
		if (usbkb_get_key(usbkb.no, &key) == 0) {
			data->len = 1;
			data->keycode[0] = key;
			data->led = usbkb.last.led;
			data->mkey = usbkb.last.mkey;
		} else {
			data->len = 0;
		}
		return USBKB_OK;
	}
	if (USBKB_RAW_KEY(bytes, 0) == USBKEYC_E_ROLLOVER) {
		q->rep_state = REP_OFF;
		data->len = 0;
		return USBKB_OK;
	}

	cur.led = buf->report.led;
	cur.len = buf->report.len;
	cur.mkey = buf->report.mkey;
	USBKB_COPY_KEYS(bytes, &cur, i, j);
	usbkb_clear_keybuf(usbkb.no);

	if (cur.keycode[0] == USBKEYC_NO_EVENT || cur.mkey != usbkb.last.mkey) { /* NOTE: bug: key unset if len == 0 */
		data->keycode[0] = USBKEYC_NO_EVENT;
		data->len = 1;
		q->rep_key = USBKEYC_NO_EVENT;
		data->led = cur.led;
		data->mkey = cur.mkey;
		q->rep_state = REP_OFF;
	} else {
		if (usbkb.last.keycode[0] != USBKEYC_NO_EVENT) {
			n = 0;
			for (i = 0; i < cur.len; i++) {
				for (j = 0; j < usbkb.last.len; j++) {
					if (cur.keycode[i] == usbkb.last.keycode[j]) {
						break;
					}
				}
				if (j == usbkb.last.len) {
					data->keycode[n++] = cur.keycode[i];
				}
			}
			data->len = n;
		} else {
			for (i = 0; i < cur.len; i++) {
				data->keycode[i] = cur.keycode[i];
			}
			data->len = i;
		}
		data->led = cur.led;
		data->mkey = cur.mkey;
		USBKB_CONVERT(data);
		if (data->len > 0) {
			q->rep_key = data->keycode[data->len - 1];
			if (USBKB_REPEAT_ENABLED(q)) {
				q->rep_state = REP_START;
			}
		} else {
			usbkb_conv_keys(usbkb.no, cur.mkey, cur.led, cur.len, cur.keycode, conv);
			for (i = 0; i < cur.len; i++) {
				if (conv[i] == q->rep_key) {
					break;
				}
			}
			if (i == cur.len) {
				q->rep_state = REP_OFF;
				data->len = 1;
				data->keycode[0] = USBKEYC_NO_EVENT;
				data->led = cur.led; /* redundant as written */
				data->mkey = cur.mkey; /* redundant as written */
			}
		}
	}

	s = (u_char *)&cur;
	d = (u_char *)&usbkb.last;
	for (i = 0; i < sizeof(USBKBDATA_t); i++) {
		*d++ = *s++;
	}
	return USBKB_OK;
}

static int usbkb_recv_location(void)
{
	u_char *location = usbkb.result;
	u_char *buf = usbkb_rbuf.bytes;
	int i;

	if (buf[USBKB_PORTS - 1] != 0) { /* NOTE: bug: the all-zero error reply passes this test */
		return USBKB_NG;
	}
	for (i = 0; i < USBKB_PORTS; i++) {
		*location++ = *buf++;
	}
	return USBKB_OK;
}

/* The IOP complements the value if it rejects the request. */
#define USBKB_LED_ACK() (usbkb_rbuf.echo.value == usbkb_sbuf.request.value)

static int usbkb_recv_ledstatus(void)
{
	return USBKB_LED_ACK() ? USBKB_OK : USBKB_NG;
}

static int usbkb_recv_ledmode(void)
{
	return USBKB_LED_ACK() ? USBKB_OK : USBKB_NG;
}

/* the reply handlers, by command. CLEARRBUF has no reply data. */
usbkb_recv_handler usbkb_recv_func[] = {
	NULL,
	usbkb_recv_info, /* USBKB_CMD_GETINFO */
	usbkb_recv_read, /* USBKB_CMD_READ */
	usbkb_recv_location, /* USBKB_CMD_GETLOCATION */
	usbkb_recv_ledstatus, /* USBKB_CMD_SETLEDSTATUS */
	usbkb_recv_ledmode, /* USBKB_CMD_SETLEDMODE */
};

static int usbkb_vblank_handler(int cause)
{
	usbkb_keyq *q;
	int i;

	for (i = 0; i < usbkb.max_connect; i++) {
		q = &usbkb.unit[i].q;
		if (USBKB_REPEAT_ENABLED(q)) {
			switch (q->rep_state) {
			case REP_OFF:
				break;
			case REP_START:
			case REP_ON:
				q->rep_count++;
				break;
			}
		}
	}
	ExitHandler();
	return 0;
}

static int usbkb_clear_keybuf(int no)
{
	usbkb_keyq *q = &usbkb.unit[no].q;

	q->len = 0;
	q->wp = 0;
	q->rp = 0;
	q->rep_count = 0;
	return 0;
}

static int usbkb_put_key(int no, u_short key)
{
	usbkb_keyq *q = &usbkb.unit[no].q;

	if (q->len >= USBKB_KEYBUF) {
		return -1;
	}
	q->buf[q->wp++] = key;
	if (q->wp >= USBKB_KEYBUF) {
		q->wp = 0;
	}
	q->len++;
	return 0;
}

static int usbkb_get_key(int no, u_short *key)
{
	usbkb_keyq *q = &usbkb.unit[no].q;

	if (q->len <= 0) {
		return -1;
	}
	*key = q->buf[q->rp++];
	if (q->rp >= USBKB_KEYBUF) {
		q->rp = 0;
	}
	q->len--;
	return 0;
}

static int usbkb_conv_keys(int no, u_char mkey, u_char led, int len, u_short *src, u_short *dst)
{
	usbkb_unit *u = &usbkb.unit[no];
	int i;
	int ret = 0;

	switch (u->code_type) {
	case USBKB_CODETYPE_RAW:
		for (i = 0; i < len && src[i] != USBKEYC_NO_EVENT; i++) {
			dst[i] = src[i];
		}
		ret = i;
		break;
	case USBKB_CODETYPE_ASCII:
		for (i = 0; i < len && src[i] != USBKEYC_NO_EVENT; i++) {
			dst[i] = sceUsbKbCnvRawCode(u->arrange, mkey, led, src[i]);
		}
		ret = i;
		break;
	}
	return ret;
}

u_short sceUsbKbCnvRawCode(int arrange, int mkey, int led, u_short rawcode)
{
	const u_short *map = NULL;
	int shift = (mkey & (USBKB_MKEY_L_SHIFT | USBKB_MKEY_R_SHIFT)) != 0;
	u_short code;

	switch (arrange) {
	case USBKB_ARRANGEMENT_101:
		map = usbkb_map_101[shift];
		break;
	case USBKB_ARRANGEMENT_106:
		map = usbkb_map_106[shift];
		break;
	case USBKB_ARRANGEMENT_106_KANA:
		map = usbkb_map_106_kana[shift];
		break;
	default:
		printf("Arrangement error!\n");
		break;
	}
	if (rawcode == USBKEYC_NO_EVENT) {
		return USBKEYC_NO_EVENT;
	}
	if (rawcode >= USBKB_RAW_CODES) {
		return rawcode;
	}
	code = map[rawcode]; /* NOTE: bug: an invalid arrangement leaves map null */
	if (code == USBKB_KEYPAD) {
		code = usbkb_keypad_code(led, rawcode);
	}
	if (code == USBKB_RAWDAT) {
		code = rawcode | USBKB_RAWDAT;
	}
	if (code >= 'a' && code <= 'z' && (led & USBKB_LED_CAPS_LOCK)) {
		code -= 'a' - 'A';
	}
	return code;
}

static u_short usbkb_keypad_code(u_char led, u_char raw)
{
	u_short code = raw;
	int num = led & USBKB_LED_NUM_LOCK;
	u_int i;

	for (i = 0; i < USBKB_KEYPAD_KEYS; i++) {
		if (raw == usbkb_keypad_tab[num][i].raw) {
			code = usbkb_keypad_tab[num][i].code | USBKB_KEYPAD;
			break;
		}
	}
	return code;
}

int sceUsbKbSetReadMode(int no, int rmode)
{
	USBKB_CHECK_NO(no);
	if (rmode < USBKB_RMODE_INPUTCHAR || rmode > USBKB_RMODE_PACKET) {
		return USBKB_E_PAR2;
	}
	if (rmode != usbkb.unit[no].read_mode) { /* NOTE: bug: keeps stale queue length and repeat state */
		usbkb.unit[no].q.rep_count = 0;
		usbkb.unit[no].q.wp = 0;
		usbkb.unit[no].q.rp = 0;
		usbkb.last.len = 0;
		usbkb.unit[no].q.rep_key = USBKEYC_NO_EVENT;
	}
	usbkb.unit[no].read_mode = rmode;
	return USBKB_OK;
}

int sceUsbKbClearRbuf(u_int no)
{
	usbkb_unit *u;

	USBKB_CHECK_NO(no);
	usbkb_sbuf.request.no = no;
	USBKB_CALL(USBKB_CMD_CLEARRBUF, 0, "sceUsbKbRead"); /* NOTE: bug: reports a read error on failure */
	u = &usbkb.unit[no];
	u->q.rep_state = REP_OFF;
	u->q.rep_count = 0;
	u->q.rep_key = USBKEYC_NO_EVENT;
	u->q.wp = 0;
	u->q.rp = 0;
	u->q.len = 0;
	return USBKB_OK;
}

/* Key maps of the three arrangements, unshifted and shifted, by raw code:
 * RAW passes the raw code on, PAD looks it up in usbkb_keypad_tab. */
#define RAW USBKB_RAWDAT
#define PAD USBKB_KEYPAD

/* clang-format off */
const u_short usbkb_map_101[2][USBKB_RAW_CODES] = {
	{
		USBKEYC_NO_EVENT, RAW, RAW, RAW, 'a', 'b', 'c', 'd',
		'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l',
		'm', 'n', 'o', 'p', 'q', 'r', 's', 't',
		'u', 'v', 'w', 'x', 'y', 'z', '1', '2',
		'3', '4', '5', '6', '7', '8', '9', '0',
		'\n', RAW, '\b', '\t', ' ', '-', '=', '[',
		']', '\\', '#', ';', '\'', '`', ',', '.',
		'/', RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, PAD, PAD, PAD, PAD, PAD,
		PAD, PAD, PAD, PAD, PAD, PAD, PAD, PAD,
		PAD, PAD, PAD, PAD, '\\', RAW, RAW, PAD,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, PAD, PAD, RAW,
		RAW, RAW, RAW, RAW, PAD, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
	},
	{
		USBKEYC_NO_EVENT, RAW, RAW, RAW, 'A', 'B', 'C', 'D',
		'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L',
		'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T',
		'U', 'V', 'W', 'X', 'Y', 'Z', '!', '@',
		'#', '$', '%', '^', '&', '*', '(', ')',
		'\n', RAW, '\b', '\t', ' ', '~', '+', '{', /* NOTE: bug: Shift-minus gives '~' instead of '_' */
		'}', '|', '~', ':', '"', '~', '<', '>',
		'?', RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, PAD, PAD, PAD, PAD, PAD,
		PAD, PAD, PAD, PAD, PAD, PAD, PAD, PAD,
		PAD, PAD, PAD, PAD, '|', RAW, RAW, PAD,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, PAD, PAD, RAW,
		RAW, RAW, RAW, RAW, PAD, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
	},
};

const u_short usbkb_map_106[2][USBKB_RAW_CODES] = {
	{
		USBKEYC_NO_EVENT, RAW, RAW, RAW, 'a', 'b', 'c', 'd',
		'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l',
		'm', 'n', 'o', 'p', 'q', 'r', 's', 't',
		'u', 'v', 'w', 'x', 'y', 'z', '1', '2',
		'3', '4', '5', '6', '7', '8', '9', '0',
		'\n', RAW, '\b', '\t', ' ', '-', '^', '@',
		'[', '\\', ']', ';', ':', RAW, ',', '.',
		'/', RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, PAD, PAD, PAD, PAD, PAD,
		PAD, PAD, PAD, PAD, PAD, PAD, PAD, PAD,
		PAD, PAD, PAD, PAD, '\\', RAW, RAW, PAD,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, PAD, PAD, RAW,
		RAW, '\\', RAW, RAW, PAD, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
	},
	{
		USBKEYC_NO_EVENT, RAW, RAW, RAW, 'A', 'B', 'C', 'D',
		'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L',
		'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T',
		'U', 'V', 'W', 'X', 'Y', 'Z', '!', '"',
		'#', '$', '%', '&', '\'', '(', ')', '~',
		'\n', RAW, '\b', '\t', ' ', '=', '~', '`',
		'{', '|', '}', '+', '*', RAW, '<', '>',
		'?', RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, PAD, PAD, PAD, PAD, PAD,
		PAD, PAD, PAD, PAD, PAD, PAD, PAD, PAD,
		PAD, PAD, PAD, PAD, '|', RAW, RAW, PAD,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, PAD, PAD, '_',
		RAW, '|', RAW, RAW, PAD, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
	},
};

/* Single-byte kana in JIS X 0201. */
const u_short usbkb_map_106_kana[2][USBKB_RAW_CODES] = {
	{
		USBKEYC_NO_EVENT, RAW, RAW, RAW, 0xc1, 0xba, 0xbf, 0xbc,
		0xb2, 0xca, 0xb7, 0xb8, 0xc6, 0xcf, 0xc9, 0xd8,
		0xd3, 0xd0, 0xd7, 0xbe, 0xc0, 0xbd, 0xc4, 0xb6,
		0xc5, 0xcb, 0xc3, 0xbb, 0xdd, 0xc2, 0xc7, 0xcc,
		0xb1, 0xb3, 0xb4, 0xb5, 0xd4, 0xd5, 0xd6, 0xdc,
		'\n', RAW, '\b', '\t', ' ', 0xce, 0xcd, 0xde,
		0xdf, 0xb0, 0xd1, 0xda, 0xb9, RAW, 0xc8, 0xd9,
		0xd2, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, PAD, PAD, PAD, PAD, PAD,
		PAD, PAD, PAD, PAD, PAD, PAD, PAD, PAD,
		PAD, PAD, PAD, PAD, '\\', RAW, RAW, PAD,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, PAD, PAD, 0xdb,
		RAW, 0xb0, RAW, RAW, PAD, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
	},
	{
		USBKEYC_NO_EVENT, RAW, RAW, RAW, 0xc1, 0xba, 0xbf, 0xbc,
		0xa8, 0xca, 0xb7, 0xb8, 0xc6, 0xcf, 0xc9, 0xd8,
		0xd3, 0xd0, 0xd7, 0xbe, 0xc0, 0xbd, 0xc4, 0xb6,
		0xc5, 0xcb, 0xc3, 0xbb, 0xdd, 0xaf, 0xc7, 0xcc,
		0xa7, 0xa9, 0xaa, 0xab, 0xac, 0xad, 0xae, 0xa6,
		'\n', RAW, '\b', '\t', ' ', 0xce, 0xcd, 0xde,
		0xa2, 0xb0, 0xa3, 0xda, 0xb9, RAW, 0xa4, 0xa1,
		0xa5, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, PAD, PAD, PAD, PAD, PAD,
		PAD, PAD, PAD, PAD, PAD, PAD, PAD, PAD,
		PAD, PAD, PAD, PAD, '\\', RAW, RAW, PAD,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, PAD, PAD, 0xdb,
		RAW, 0xb0, RAW, RAW, PAD, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
		RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW,
	},
};
/* clang-format on */

/* USB keyboard usages. */
enum {
	KEY_INSERT = 0x49,
	KEY_HOME,
	KEY_PAGE_UP,
	KEY_DELETE,
	KEY_END,
	KEY_PAGE_DOWN,
	KEY_RIGHT,
	KEY_LEFT,
	KEY_DOWN,
	KEY_UP,
	KEY_NUM_LOCK,
	KEY_PAD_DIVIDE,
	KEY_PAD_MULTIPLY,
	KEY_PAD_MINUS,
	KEY_PAD_PLUS,
	KEY_PAD_ENTER,
	KEY_PAD_1,
	KEY_PAD_2,
	KEY_PAD_3,
	KEY_PAD_4,
	KEY_PAD_5,
	KEY_PAD_6,
	KEY_PAD_7,
	KEY_PAD_8,
	KEY_PAD_9,
	KEY_PAD_0,
	KEY_PAD_PERIOD,
	KEY_PAD_EQUAL = 0x67,
	KEY_PAD_COMMA = 0x85,
	KEY_PAD_EQUAL_AS400,
	KEY_INTERNATIONAL6 = 0x8c
};

/* The keys of the numeric keypad, with Num Lock off and on. */
const usbkb_keypad usbkb_keypad_tab[2][USBKB_KEYPAD_KEYS] = {
	{
	    { KEY_NUM_LOCK, RAW | KEY_NUM_LOCK },
	    { KEY_PAD_DIVIDE, '/' },
	    { KEY_PAD_MULTIPLY, '*' },
	    { KEY_PAD_MINUS, '-' },
	    { KEY_PAD_PLUS, '+' },
	    { KEY_PAD_ENTER, '\n' },
	    { KEY_PAD_1, RAW | KEY_END },
	    { KEY_PAD_2, RAW | KEY_DOWN },
	    { KEY_PAD_3, RAW | KEY_PAGE_DOWN },
	    { KEY_PAD_4, RAW | KEY_LEFT },
	    { KEY_PAD_5, RAW | KEY_PAD_5 },
	    { KEY_PAD_6, RAW | KEY_RIGHT },
	    { KEY_PAD_7, RAW | KEY_HOME },
	    { KEY_PAD_8, RAW | KEY_UP },
	    { KEY_PAD_9, RAW | KEY_PAGE_UP },
	    { KEY_PAD_0, RAW | KEY_INSERT },
	    { KEY_PAD_PERIOD, RAW | KEY_DELETE },
	    { KEY_PAD_EQUAL, '=' },
	    { KEY_PAD_COMMA, ',' },
	    { KEY_PAD_EQUAL_AS400, '=' },
	    { KEY_INTERNATIONAL6, ',' },
	},
	{
	    { KEY_NUM_LOCK, RAW | KEY_NUM_LOCK },
	    { KEY_PAD_DIVIDE, '/' },
	    { KEY_PAD_MULTIPLY, '*' },
	    { KEY_PAD_MINUS, '-' },
	    { KEY_PAD_PLUS, '+' },
	    { KEY_PAD_ENTER, '\n' },
	    { KEY_PAD_1, '1' },
	    { KEY_PAD_2, '2' },
	    { KEY_PAD_3, '3' },
	    { KEY_PAD_4, '4' },
	    { KEY_PAD_5, '5' },
	    { KEY_PAD_6, '6' },
	    { KEY_PAD_7, '7' },
	    { KEY_PAD_8, '8' },
	    { KEY_PAD_9, '9' },
	    { KEY_PAD_0, '0' },
	    { KEY_PAD_PERIOD, '.' },
	    { KEY_PAD_EQUAL, '=' },
	    { KEY_PAD_COMMA, ',' },
	    { KEY_PAD_EQUAL_AS400, '=' },
	    { KEY_INTERNATIONAL6, ',' },
	},
};

#undef RAW
#undef PAD
