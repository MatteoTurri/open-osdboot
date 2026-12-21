/* USB keyboards in HID boot protocol. The EE reads the raw reports and
 * converts the key codes according to the selected keyboard layout.
 */

#include <kernel.h>
#include <sysmem.h>
#include <sysclib.h>
#include <sifrpc.h>
#include <stdio.h>
#include <usbd.h>

#define USBKB_SERVER    0x80000211

#define USBKB_MAX_STATUS 127
#define USBKB_INFO_SIZE (2 + USBKB_MAX_STATUS)    /* maximum, connected, status for each slot */
#define USBKB_RPC_SIZE(size) (((size) + 15) & ~15)

#define LOCATION_REPLY_SIZE 8 /* bytes cleared on error */
#define REPORT_ERROR 0xff
#define REPORTS     3
#define MAX_PACKET  64

/* lmode= */
#define NORMAL_LOAD 0
#define AUTOLOAD    1
#define TESTLOAD    2

/* the requests of libusbkb */
#define USBKB_CMD_GETINFO       1
#define USBKB_CMD_READ          2
#define USBKB_CMD_GETLOCATION   3
#define USBKB_CMD_SETLEDSTATUS  4
#define USBKB_CMD_SETLEDMODE    5
#define USBKB_CMD_CLEARRBUF     6

#define USBKB_LED_MODE_MANUAL   0
#define USBKB_LED_MODE_AUTO1    1
#define USBKB_LED_MODE_AUTO2    2

#define USBKB_LED_NUM_LOCK      0x01
#define USBKB_LED_CAPS_LOCK     0x02
#define USBKB_LED_SCROLL_LOCK   0x04
#define USBKB_LED_COMPOSE       0x08
#define USBKB_LED_KANA          0x10

#define USBKB_MKEY_L_SHIFT      0x02
#define USBKB_MKEY_R_SHIFT      0x20
#define USBKB_MKEY_SHIFT        (USBKB_MKEY_L_SHIFT | USBKB_MKEY_R_SHIFT)

/* HID */
#define HID_SUBCLASS_BOOT       1
#define HID_PROTOCOL_KEYBOARD   1
#define HID_REQ_SET_REPORT      0x09
#define HID_REQ_SET_IDLE        0x0a
#define HID_REPORT_OUTPUT       2

#define IS_BOOT_KEYBOARD(iface) \
    ((iface)->bInterfaceClass == USB_CLASS_HID && (iface)->bInterfaceSubClass == HID_SUBCLASS_BOOT \
        && (iface)->bInterfaceProtocol == HID_PROTOCOL_KEYBOARD)

/* key codes (HID usage page 7) */
#define KEY_CAPS_LOCK           0x39
#define KEY_SCROLL_LOCK         0x47
#define KEY_NUM_LOCK            0x53
#define KEY_LANG1               0x90
#define KEY_LEFT_GUI            0xe3

/* Each queued report starts with the LED state and the byte count. */
enum {
	REPORT_LED,
	REPORT_COUNT,
	REPORT_DATA
};

typedef u_char Report[REPORT_DATA + MAX_PACKET];

typedef struct {
	int id, number;
	int control, input;
	int size, interface, alternate;
	int count;
	u_char led, locks, mode;
	int rp, wp, pending;
	Report reports[REPORTS];
	u_char data[1];             /* the allocation includes the input packet */
} Keyboard;

static int probe(int id);
static int attach(int id);
static int detach(int id);
static void release_tables(void);
static void rpc_thread(void);
static void *dispatch(u_int fno, void *buf, int size);
static void *get_info(u_int fno, void *buf, int size);
static void *read_report(u_int fno, void *buf, int size);
static void *get_location(u_int fno, void *buf, int size);
static void *set_led_status(u_int fno, void *buf, int size);
static void *set_led_mode(u_int fno, void *buf, int size);
static void *clear_rbuf(u_int fno, void *buf, int size);
static Keyboard *new_keyboard(int id, int size, int interface, int alternate);
static void free_keyboard(Keyboard *kb);
static void status_done(int result, int count, void *arg);
static void config_done(int result, int count, void *arg);
static void interface_done(int result, int count, void *arg);
static void set_idle_request(Keyboard *kb);
static void idle_done(int result, int count, void *arg);
static void start_transfer(Keyboard *kb);
static void data_transfer_done(int result, int count, void *arg);
static void led_transfer_done(int result, int count, void *arg);

static char __ps2_libinfo__[16] = "PsIIusbkb   2340";    /* unused, but part of the layout */
ModuleInfo Module = { "USB_Keyboard_Driver", 0x0202 };
static sceUsbdLddOps driver = { NULL, NULL, "usbkeybd", probe, attach, detach };

static int connected;
static int max_keyboards;
static Keyboard **keyboards;
static u_char **locations;
static int debug;
static u_char rpc_buf[USBKB_RPC_SIZE(USBKB_INFO_SIZE)];
static int resident_flag;
static int load_mode;

#define LOG_ERROR(kb, name, rc) \
    if (rc) { \
        printf("usbkeybd%d: %s -> 0x%x\n", (kb)->number, name, rc); \
    }

int start(int argc, char **argv)
{
	int ret;
	struct ThreadParam param;
	int id, i, j;

	printf("USB Keyboard Driver 1.03\n");
	load_mode = NORMAL_LOAD;
	max_keyboards = 2;
	debug = 0;
	for (i = 0; i < argc; i++) {
		for (j = 0; argv[i][j]; j++) {
			if (argv[i][j] == '=') {
				argv[i][j] = 0;
				j++;
				break;
			}
		}
		if (!strcmp(argv[i], "lmode")) {
			if (!strcmp(&argv[i][j], "AUTOLOAD")) {
				load_mode = AUTOLOAD;
				break;
			}
			if (!strcmp(&argv[i][j], "TESTLOAD")) {
				load_mode = TESTLOAD;
				break;
			}
		}
		if (!strcmp(argv[i], "keybd")) {
			max_keyboards = strtol(&argv[i][j], NULL, 10);
			if (max_keyboards <= 0) {
				max_keyboards = 1;
			}
			if (max_keyboards > USBKB_MAX_STATUS) {
				max_keyboards = USBKB_MAX_STATUS;
			}
		}
		if (!strcmp(argv[i], "debug")) {
			debug = strtol(&argv[i][j], NULL, 10);
		}
	}
	printf("Max Keyboards : %d\n", max_keyboards);
	printf("Debug level : %d\n", debug);
	keyboards = AllocSysMemory(ALLOC_FIRST, max_keyboards * sizeof(*keyboards), NULL);
	if (!keyboards) {
		return NO_RESIDENT_END;
	}
	locations = AllocSysMemory(ALLOC_FIRST, max_keyboards * sizeof(*locations), NULL);
	if (!locations) {
		FreeSysMemory(keyboards);
		return NO_RESIDENT_END;
	}
	for (i = 0; i < max_keyboards; i++) {
		locations[i] = AllocSysMemory(ALLOC_FIRST, USB_MAX_PATH, NULL);
		if (!locations[i]) {
			FreeSysMemory(keyboards);
			for (j = 0; j < i; j++) {
				FreeSysMemory(locations[j]);
			}
			return NO_RESIDENT_END;    /* NOTE: bug: the locations table is never freed */
			FreeSysMemory(locations);    /* redundant as written */
		}
	}
	connected = 0;
	for (i = 0; i < max_keyboards; i++) {
		keyboards[i] = NULL;
		locations[i][0] = 0;
	}
	switch (load_mode) {
	case NORMAL_LOAD:
		resident_flag = 1;
		break;
	case AUTOLOAD:
		printf("usbkeybd : AUTOLOAD MODE\n");
		resident_flag = 0;
		break;
	case TESTLOAD:
		printf("usbkeybd : TESTLOAD MODE\n");
		resident_flag = 0;
		break;
	}
	ret = sceUsbdRegisterLdd(&driver);
	if (ret) {
		printf("usbkeybd: sceUsbdRegisterLdd -> 0x%x\n", ret);
	}
	if (load_mode == TESTLOAD) {
		sceUsbdUnregisterLdd(&driver);
		release_tables();
		if (resident_flag == 1) {
			return 5;           /* not resident, and a keyboard is connected */
		} else {
			return NO_RESIDENT_END;
		}
	}
	if (!resident_flag) {
		sceUsbdUnregisterLdd(&driver);
		release_tables();
		return NO_RESIDENT_END;
	}
	param.attr = TH_C;
	param.entry = rpc_thread;
	param.initPriority = 50;
	param.stackSize = 4096;
	param.option = 0;
	id = CreateThread(&param);
	if (id > 0) {
		StartThread(id, 0);
		ret = RESIDENT_END;
	} else {
		sceUsbdUnregisterLdd(&driver);
		release_tables();
		ret = NO_RESIDENT_END;
	}
	return ret;
}

static void release_tables(void)
{
	int i;

	FreeSysMemory(keyboards);
	for (i = 0; i < max_keyboards; i++) {
		FreeSysMemory(locations[i]);
	}
	FreeSysMemory(locations);
}

static void rpc_thread(void)
{
	sceSifQueueData queue;
	sceSifServeData server;

	sceSifInitRpc(0);
	sceSifSetRpcQueue(&queue, GetThreadId());
	sceSifRegisterRpc(&server, USBKB_SERVER, dispatch, rpc_buf, NULL, NULL, &queue);
	sceSifRpcLoop(&queue);
}

static void *dispatch(u_int fno, void *buf, int size)
{
	switch (fno) {
	case USBKB_CMD_GETINFO:
		get_info(fno, buf, size);
		break;
	case USBKB_CMD_READ:
		read_report(fno, buf, size);
		break;
	case USBKB_CMD_GETLOCATION:
		get_location(fno, buf, size);
		break;
	case USBKB_CMD_SETLEDSTATUS:
		set_led_status(fno, buf, size);
		break;
	case USBKB_CMD_SETLEDMODE:
		set_led_mode(fno, buf, size);
		break;
	case USBKB_CMD_CLEARRBUF:
		clear_rbuf(fno, buf, size);
		break;
	default:
		printf("usbkeybd.irx : Illegal function No.%d from EE\n", fno);
	}
	return buf;
}

static void *get_info(u_int fno, void *buf, int size)
{
	u_char *p = buf;
	int i;

	*p++ = max_keyboards;
	*p++ = connected;
	for (i = 0; i < max_keyboards; i++) {
		if (keyboards[i]) {
			*p++ = 1;
		} else {
			*p++ = 0;
		}
	}
	return buf;
}

static void *read_report(u_int fno, void *buf, int size)
{
	int state;
	u_char *p = buf;
	Keyboard *kb;
	int i;
	u_char *report;

	if (*p > max_keyboards) { /* NOTE: bug: lets max_keyboards through, one past the table */
		printf("Illegal index_no : %d\n", *p);
		p[REPORT_COUNT] = REPORT_ERROR;
		return buf;
	}
	kb = keyboards[*p];
	if (!kb) {
		printf("USB keyboard %d is not connected!\n", *p);
		p[REPORT_COUNT] = REPORT_ERROR;
		return buf;
	}
	CpuSuspendIntr(&state);
	if (kb->pending > 0) {
		report = kb->reports[kb->rp];
		*p++ = report[REPORT_LED];
		*p++ = report[REPORT_COUNT];
		for (i = 0; i < kb->size; i++) {
			*p++ = report[i + REPORT_DATA];
		}
		if (++kb->rp >= REPORTS) {
			kb->rp = 0;
		}
		kb->pending--;
	} else {
		*p++ = kb->led;
		*p++ = 0;
		for (i = 0; i < kb->size; i++) {
			*p++ = 0;
		}
	}
	CpuResumeIntr(state);
	return buf;
}

static void *get_location(u_int fno, void *buf, int size)
{
	u_char *p = buf;
	u_char location[USB_MAX_PATH];
	int i, id, ret;

	if (*p >= max_keyboards) {
		printf("Illegal USB keyboard number! : %d\n", *p);
		for (i = 0; i < LOCATION_REPLY_SIZE; i++) {
			*p++ = 0;
		}
		return buf;
	}
	if (!keyboards[*p]) {
		printf("USB keyboard %d is not connected!\n", *p);
		for (i = 0; i < LOCATION_REPLY_SIZE; i++) {
			*p++ = 0;
		}
		return buf;
	}
	id = keyboards[*p]->id;
	ret = sceUsbdGetDeviceLocation(id, location);
	if (ret) {
		LOG_ERROR(keyboards[*p], "sceUsbdGetDeviceLocation", ret);
		for (i = 0; i < LOCATION_REPLY_SIZE; i++) {
			*p++ = 0;
		}
		return buf;
	}
	for (i = 0; i < USB_MAX_PATH; i++) {
		*p++ = location[i];
	}
	return buf;
}

static void *set_led_status(u_int fno, void *buf, int size)
{
	u_char *p = buf;
	Keyboard *kb;
	int ret;

	if (*p >= max_keyboards) {
		printf("Illegal USB keyboard number! : %d\n", *p);
		p[1] = ~p[1];
		return buf;
	}
	if (!(kb = keyboards[*p])) {
		printf("Keyboard %d is not connected.\n", *p);
		p[1] = ~p[1];
		return buf;
	}
	kb->led = p[1];
	ret = sceUsbdControlTransfer(kb->control, USB_DIR_OUT | USB_TYPE_CLASS | USB_RECIP_INTERFACE,
	    HID_REQ_SET_REPORT, HID_REPORT_OUTPUT << 8, kb->interface, 1, &kb->led, status_done, kb);
	if (ret) {
		LOG_ERROR(kb, "SET_REPORT", ret);
		p[1] = ~p[1];
		return buf;
	}
	p[1] = kb->led;
	return buf;
}

static void status_done(int result, int count, void *arg)
{
	Keyboard *kb = arg;

	LOG_ERROR(kb, "set_led_status", result);
}

static void *set_led_mode(u_int fno, void *buf, int size)
{
	u_char *p = buf;
	Keyboard *kb;

	if (*p >= max_keyboards) {
		printf("Illegal USB keyboard number! : %d\n", *p);
		p[1] = ~p[1];
		return buf;
	}
	if (!(kb = keyboards[*p])) {
		printf("Keyboard %d is not connected.\n", *p);
		p[1] = ~p[1];
		return buf;
	}
	kb->mode = p[1];
	p[1] = kb->mode;
	return buf;
}

static void *clear_rbuf(u_int fno, void *buf, int size)
{
	u_char *p = buf;
	Keyboard *kb;
	int state;

	if (*p >= max_keyboards) {
		printf("clear_rbuf() : Illegal USB keyboard number! : %d\n", *p);
		return buf;
	}
	if (!(kb = keyboards[*p])) {
		printf("clear_rbuf() : Keyboard %d is not connected.\n", *p);
		return buf;
	}
	CpuSuspendIntr(&state);
	kb->wp = 0;
	kb->rp = 0;
	kb->pending = 0;
	CpuResumeIntr(state);
	return buf;
}

static int probe(int id)
{
	UsbDeviceDescriptor *dev;
	UsbInterfaceDescriptor *iface;

	if (!(dev = sceUsbdScanStaticDescriptor(id, NULL, USB_DT_DEVICE))) {
		return 0;
	}
	if (dev->bDeviceClass != USB_CLASS_PER_INTERFACE) {
		return 0;
	}
	if (dev->bNumConfigurations != 1) {
		return 0;
	}
	iface = (UsbInterfaceDescriptor *)dev;
	if (!(iface = sceUsbdScanStaticDescriptor(id, iface, USB_DT_INTERFACE))) {
		return 0;
	}
	if (!IS_BOOT_KEYBOARD(iface)) {
		return 0;
	}
	if (debug > 0) {
		printf("usbkeybd : resident_flag is ON\n");
	}
	resident_flag = 1;
	if (load_mode == TESTLOAD) {
		return 0;
	}
	return 1;
}

static int attach(int id)
{
	UsbConfigDescriptor *config;
	UsbInterfaceDescriptor *iface;
	UsbEndpointDescriptor *ep;
	Keyboard *kb;
	int size, ret;

	if (!(config = sceUsbdScanStaticDescriptor(id, NULL, USB_DT_CONFIG))) {
		return -1;
	}
	iface = (UsbInterfaceDescriptor *)config;
	if (!(iface = sceUsbdScanStaticDescriptor(id, iface, USB_DT_INTERFACE))) {
		return 0;
	}
	if (!IS_BOOT_KEYBOARD(iface)) {
		return 0;
	}
	if (iface->bNumEndpoints != 1) {
		return -1;
	}
	if (!(ep = sceUsbdScanStaticDescriptor(id, iface, USB_DT_ENDPOINT))) {
		return -1;
	}
	if (!(ep->bEndpointAddress & USB_ENDPOINT_DIR_MASK)) {
		return -1;
	}
	if ((ep->bmAttributes & USB_ENDPOINT_XFERTYPE_MASK) != USB_ENDPOINT_XFER_INT) {
		return -1;
	}
	size = ep->wMaxPacketSizeLB | (ep->wMaxPacketSizeHB << 8);
	if (size > MAX_PACKET) {
		return -1;
	}
	kb = new_keyboard(id, size, iface->bInterfaceNumber, iface->bAlternateSetting);
	if (!kb) {
		return -1;
	}
	if ((kb->control = sceUsbdOpenPipe(id, NULL)) < 0) {
		return -1;                  /* NOTE: bug: kb is not freed */
	}
	if ((kb->input = sceUsbdOpenPipe(id, ep)) < 0) {
		free_keyboard(kb);
		return -1;
	}
	sceUsbdSetPrivateData(id, kb);
	if ((ret = sceUsbdSetConfiguration(kb->control, config->bConfigurationValue, config_done, kb))) {
		LOG_ERROR(kb, "sceUsbdSetConfiguration", ret);
		return -1;
	}
	ret = sceUsbdGetDeviceLocation(id, locations[kb->number]);
	if (ret) {
		LOG_ERROR(kb, "sceUsbdGetDeviceLocation", ret);
		return -1;
	}
	if (debug > 0) {
		printf("dev_id:%d\n", id);
		printf("usbkeybd%d: attached (port=", kb->number);
		for (ret = 0; ret < USB_MAX_PATH && locations[kb->number][ret]; ret++) {
			printf("%s%d", ret ? "," : "", locations[kb->number][ret]);
		}
		printf(")\n");
	}
	connected++;
	keyboards[kb->number] = kb;
	return 0;
}

/* Reconnecting on the same chain of hub ports keeps the keyboard number. */
static Keyboard *new_keyboard(int id, int size, int interface, int alternate)
{
	Keyboard *kb;
	u_char location[USB_MAX_PATH];
	int i, j, ret;

	if (connected >= max_keyboards) {
		return NULL;
	}
	if ((kb = AllocSysMemory(ALLOC_FIRST, sizeof(Keyboard) + size, NULL))) {
		kb->id = id;
		ret = sceUsbdGetDeviceLocation(id, location);
		if (ret) {
			LOG_ERROR(kb, "sceUsbdGetDeviceLocation", ret);    /* NOTE: bug: number is uninitialized */
			return NULL;            /* NOTE: bug: kb is not freed */
		}
		for (i = 0; i < max_keyboards; i++) {
			for (j = 0; j < USB_MAX_PATH; j++) {
				if (locations[i][j] != location[j]) {
					break;
				}
			}
			if (j == USB_MAX_PATH) {
				kb->number = i;
				break;
			}
		}
		if (i == max_keyboards) {
			for (i = 0; i < max_keyboards; i++) {
				if (!keyboards[i]) {
					break;
				}
			}
			if (i < max_keyboards) {
				kb->number = i;
			} else {
				printf("logical error\n");
				return NULL;        /* NOTE: bug: kb is not freed */
			}
		}
		kb->size = size;
		kb->interface = interface;
		kb->alternate = alternate;
		kb->count = 0;
		kb->led = 0;
		kb->locks = 0;
		kb->mode = USBKB_LED_MODE_AUTO1;
		kb->rp = 0;
		kb->wp = 0;
		kb->pending = 0;
	}
	return kb;
}

static void free_keyboard(Keyboard *kb)
{
	FreeSysMemory(kb);
}

static void config_done(int result, int count, void *arg)
{
	Keyboard *kb = arg;
	int ret;

	LOG_ERROR(kb, "sceUsbdSetConfiguration", result);
	if (kb->alternate > 0) {
		ret = sceUsbdSetInterface(kb->control, kb->interface, kb->alternate, interface_done, kb);
		LOG_ERROR(kb, "sceUsbdSetInterface", ret);    /* NOTE: bug: input never starts on error */
	} else {
		set_idle_request(kb);
	}
}

static void interface_done(int result, int count, void *arg)
{
	Keyboard *kb = arg;

	LOG_ERROR(kb, "sceUsbdSetInterface", result);
	set_idle_request(kb);
}

static void set_idle_request(Keyboard *kb)
{
	int ret;

	ret = sceUsbdControlTransfer(kb->control, USB_DIR_OUT | USB_TYPE_CLASS | USB_RECIP_INTERFACE, HID_REQ_SET_IDLE,
	    0, kb->interface, 0, NULL, idle_done, kb);
	LOG_ERROR(kb, "set_idle_request", ret);    /* NOTE: bug: input never starts on error */
}

static void idle_done(int result, int count, void *arg)
{
	Keyboard *kb = arg;

	LOG_ERROR(kb, "set_idle_request_done", result);
	start_transfer(kb);
}

static void start_transfer(Keyboard *kb)
{
	int ret;

	ret = sceUsbdInterruptTransfer(kb->input, kb->data, kb->size, data_transfer_done, kb);
	LOG_ERROR(kb, "sceUsbdInterruptTransfer", ret);    /* NOTE: bug: input stops on error */
}

static void data_transfer_done(int result, int count, void *arg)
{
	int state;
	Keyboard *kb = arg;
	int i, ret;
	u_char *report;
	u_char locks = 0;

	LOG_ERROR(kb, "data_transfer_done:sceUsbdInterruptTransfer", result);
	if (!result) {
		if (debug > 0) {
			printf("usbkeybd%d: count=%d led=%02X data=(", kb->number, ++kb->count, kb->led);
			for (i = 0; i < count; i++) {
				printf(" %02x", kb->data[i]);
			}
			printf(" )\n");
		}
	} else {
		start_transfer(kb);
		return;
	}
	/* The first two bytes are the modifier bits and a reserved byte. */
	for (i = 2; i < count; i++) {
		switch (kb->data[i]) {
		case KEY_NUM_LOCK:
			locks |= USBKB_LED_NUM_LOCK;
			break;
		case KEY_CAPS_LOCK:
			if (kb->data[0]) {
				break;
			}
			if (kb->mode == USBKB_LED_MODE_AUTO1) {
				locks |= USBKB_LED_CAPS_LOCK;
			}
			if (kb->mode == USBKB_LED_MODE_AUTO2
			    && (kb->data[0] & USBKB_MKEY_SHIFT)) { /* NOTE: bug: no modifier is down here */
				locks |= USBKB_LED_CAPS_LOCK;
			}
			break;
		case KEY_SCROLL_LOCK:
			locks |= USBKB_LED_SCROLL_LOCK;
			break;
		case KEY_LEFT_GUI:
			locks |= USBKB_LED_COMPOSE;
			break;
		case KEY_LANG1:
			locks |= USBKB_LED_KANA;
			break;
		}
	}
	if (kb->locks != locks && kb->mode != USBKB_LED_MODE_MANUAL) {
		kb->locks = locks;
		kb->led ^= locks;
		ret = sceUsbdControlTransfer(kb->control, USB_DIR_OUT | USB_TYPE_CLASS | USB_RECIP_INTERFACE,
		    HID_REQ_SET_REPORT, HID_REPORT_OUTPUT << 8, kb->interface, 1, &kb->led, led_transfer_done, kb);
		if (ret) {
			LOG_ERROR(kb, "SET_REPORT", ret); /* NOTE: bug: input never restarts */
		}
	} else {
		start_transfer(kb);
	}
	CpuSuspendIntr(&state);
	report = kb->reports[kb->wp];
	report[REPORT_LED] = kb->led;
	report[REPORT_COUNT] = count & 0xff;
	for (i = 0; i < count; i++) {
		report[i + REPORT_DATA] = kb->data[i];
	}
	if (++kb->wp >= REPORTS) {
		kb->wp = 0;
	}
	if (kb->pending < REPORTS) {
		kb->pending++;
	} else {
		if (++kb->rp >= REPORTS) {
			kb->rp = 0;
		}
	}
	CpuResumeIntr(state);
}

static void led_transfer_done(int result, int count, void *arg)
{
	Keyboard *kb = arg;

	LOG_ERROR(kb, "led_transfer_done", result);
	start_transfer(kb);
}

static int detach(int id)
{
	Keyboard *kb;

	if (!(kb = sceUsbdGetPrivateData(id))) {
		return -1;
	}
	connected--;    /* NOTE: bug: also decremented if attach failed after setting private data */
	keyboards[kb->number] = NULL;
	if (debug > 0) {
		printf("usbkeybd%d: detached\n", kb->number);
	}
	free_keyboard(kb);
	return 0;
}
