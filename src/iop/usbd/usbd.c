/* USB module and public entry points. */

#include <sysmem.h>
#include "ohci.h"

static char __ps2_libinfo__[16] = "PsIIusbd    2300";    /* unused, but part of the layout */
ModuleInfo Module = { "USB_driver", 0x0204 };

void *usb_alloc(int size)
{
	int state;
	void *ptr;

	CpuSuspendIntr(&state);
	ptr = AllocSysMemory(ALLOC_FIRST, size, NULL);
	CpuResumeIntr(state);
	return ptr;
}

int usb_free(void *ptr)
{
	int state;
	int result;

	CpuSuspendIntr(&state);
	result = FreeSysMemory(ptr);
	CpuResumeIntr(state);
	return result;
}

/* The entry points switch to USBD's $gp. The priority change runs without the USB lock. */

#define PAGE_SHIFT 12
#define FULL_SPEED_PACKET 64

Driver driver = { -1, -1, -1, -1, -1 };
RequestQueue completed = { NULL, NULL };

int usb_lock(void)
{
	return WaitSema(driver.lock);
}

int usb_unlock(void)
{
	return SignalSema(driver.lock);
}

int sceUsbdRegisterLdd(sceUsbdLddOps *ldd)
{
	int result;
	void *gp = (void *)GetGP();

	RestoreGP();
	if (usb_lock() == 0) {
		result = register_ldd(ldd, gp);
		usb_unlock();
	} else {
		result = USB_RC_BADCONTEXT;
	}
	SetGP(gp);
	return result;
}

int sceUsbdRegisterAutoloader(sceUsbdLddOps *ldd)
{
	int result;
	void *gp = (void *)GetGP();

	RestoreGP();
	if (usb_lock() == 0) {
		result = register_autoloader(ldd, gp);
		usb_unlock();
	} else {
		result = USB_RC_BADCONTEXT;
	}
	SetGP(gp);
	return result;
}

int sceUsbdUnregisterLdd(sceUsbdLddOps *ldd)
{
	int result;
	void *gp = (void *)GetGP();

	RestoreGP();
	if (usb_lock() == 0) {
		result = unregister_ldd(ldd);
		usb_unlock();
	} else {
		result = USB_RC_BADCONTEXT;
	}
	SetGP(gp);
	return result;
}

int sceUsbdUnregisterAutoloader(void)
{
	int result;
	void *gp = (void *)GetGP();

	RestoreGP();
	if (usb_lock() == 0) {
		result = unregister_autoloader();
		usb_unlock();
	} else {
		result = USB_RC_BADCONTEXT;
	}
	SetGP(gp);
	return result;
}

void *sceUsbdScanStaticDescriptor(int dev_id, void *ptr, u_char type)
{
	void *result;
	Device *dev;
	void *gp = (void *)GetGP();

	RestoreGP();
	if (usb_lock() == 0) {
		dev = get_device(dev_id);
		if (!dev || dev->state != DEVICE_READY)
			result = NULL;
		else
			result = scan_descriptor(dev_id, ptr, type);
		usb_unlock();
	} else {
		result = NULL;
	}
	SetGP(gp);
	return result;
}

int sceUsbdGetDeviceLocation(int dev_id, u_char *path)
{
	int result;
	Device *dev;
	void *gp = (void *)GetGP();

	RestoreGP();
	result = USB_RC_BADDEV;
	if (usb_lock() == 0) {
		dev = get_device(dev_id);
		if (dev && dev->state == DEVICE_READY)
			result = device_location(dev, path);
		usb_unlock();
	} else {
		result = USB_RC_BADCONTEXT;
	}
	SetGP(gp);
	return result;
}

int sceUsbdSetPrivateData(int dev_id, void *priv)
{
	int result;
	Device *dev;
	void *gp = (void *)GetGP();

	RestoreGP();
	result = USB_RC_BADDEV;
	if (usb_lock() == 0) {
		dev = get_device(dev_id);
		if (dev) {
			dev->priv = priv;
			result = USB_RC_OK;
		}
		usb_unlock();
	} else {
		result = USB_RC_BADCONTEXT;
	}
	SetGP(gp);
	return result;
}

void *sceUsbdGetPrivateData(int dev_id)
{
	void *priv;
	Device *dev;
	void *gp = (void *)GetGP();

	RestoreGP();
	priv = NULL;
	if (usb_lock() == 0) {
		dev = get_device(dev_id);
		if (dev)
			priv = dev->priv;
		usb_unlock();
	}
	SetGP(gp);
	return priv;
}

static inline int open_device_pipe(int id, UsbEndpointDescriptor *desc, int aligned)
{
	int result;
	Device *dev;
	Pipe *pipe;
	void *gp = (void *)GetGP();

	RestoreGP();
	if (usb_lock() == 0) {
		dev = get_device(id);
		if (!dev)
			result = -1;
		else {
			pipe = open_pipe(dev, desc, aligned);
			result = pipe ? pipe->id : -1;
		}
		usb_unlock();
	} else {
		result = -1;
	}
	SetGP(gp);
	return result;
}

int sceUsbdOpenPipe(int dev_id, UsbEndpointDescriptor *edesc)
{
	return open_device_pipe(dev_id, edesc, 0);
}

int sceUsbdOpenPipeAligned(int dev_id, UsbEndpointDescriptor *edesc)
{
	return open_device_pipe(dev_id, edesc, 1);
}

int sceUsbdClosePipe(int pipe_id)
{
	int result;
	Pipe *pipe;
	void *gp = (void *)GetGP();

	RestoreGP();
	if (usb_lock() == 0) {
		pipe = get_pipe(pipe_id);
		result = pipe ? close_pipe(pipe) : USB_RC_BADPIPE;
		usb_unlock();
	} else {
		result = USB_RC_BADCONTEXT;
	}
	SetGP(gp);
	return result;
}

static void transfer_done(Request *req)
{
	int state;

	CpuSuspendIntr(&state);
	APPEND(completed.head, completed.tail, req);
	CpuResumeIntr(state);
	SetEventFlag(driver.callback_event, USB_EVENT);
}

int sceUsbdTransferPipe(int pipe_id, void *ptr, int len, void *option, sceUsbdDoneCallback done_cb, void *arg)
{
	Pipe *pipe;
	Request *req;
	UsbDeviceRequest *setup = option;
	int result;
	void *gp = (void *)GetGP();

	RestoreGP();
	if (usb_lock() != 0) {
		SetGP(gp);
		return USB_RC_BADCONTEXT;
	}
	pipe = get_pipe(pipe_id);
	if (!pipe) {
		result = USB_RC_BADPIPE;
		goto out;
	}
	if (ptr && len > 0) {
		/* An OHCI transfer descriptor spans at most two pages. */
		u_int first = (u_int)ptr >> PAGE_SHIFT;
		u_int last = ((u_int)ptr + len - 1) >> PAGE_SHIFT;

		if (last - first > 1) {
			result = USB_RC_BADLENGTH;
			goto out;
		}
		if ((pipe->aligned && ((u_int)ptr & 3)) /* NOTE: bug: setup can be read before the null check */
		    || (pipe->schedule == PIPE_CONTROL && ((u_int)ptr & 3) && !(setup->requesttype & USB_DIR_IN)
		        && ED_PACKET_SIZE(pipe->ed) == FULL_SPEED_PACKET && len >= FULL_SPEED_PACKET - 1)) {
			result = USB_RC_BADALIGN;
			goto out;
		}
		if (pipe->schedule == PIPE_ISOC && ED_PACKET_SIZE(pipe->ed) < (u_int)len) {
			result = USB_RC_BADLENGTH;
			goto out;
		}
	}
	req = alloc_request();
	if (!req) {
		result = USB_RC_IOREQ;
		goto out;
	}
	req->arg = arg;
	req->callback = done_cb;
	req->gp = gp;
	switch (pipe->schedule) {
	case PIPE_CONTROL:
		if (!setup) {
			free_request(req);
			result = USB_RC_BADOPTION;
			break;
		}
		if (setup->length != len) {
			free_request(req);
			result = USB_RC_BADLENGTH;
			break;
		}
		result = control_request(pipe, req, setup->requesttype, setup->request, setup->value, setup->index,
		    setup->length, ptr, transfer_done);
		break;
	case PIPE_ISOC:
		req->option = setup;
		/* fall through */
	case PIPE_BULK:
	default:
		result = submit_request(pipe, req, ptr, len, transfer_done);
		break;
	}
out:
	usb_unlock();
	SetGP(gp);
	return result;
}

int sceUsbdChangeThreadPriority(int intr_priority, int callback_priority)
{
	int result;
	void *gp = (void *)GetGP();

	RestoreGP();
	result = 0;
	if (config.intr_priority != intr_priority) { /* NOTE: bug: even rejected priorities are saved */
		result = ChangeThreadPriority(driver.intr_thread, config.intr_priority = intr_priority);
		if (result != 0)
			goto out;
	}
	if (config.callback_priority != callback_priority)
		result = ChangeThreadPriority(driver.callback_thread, config.callback_priority = callback_priority);
out:
	SetGP(gp);
	return result;
}

int sceUsbdGetReportDescriptor(int dev_id, int configuration, int interface, void **data, int *length)
{
	int result;
	Device *dev;
	Report *report;
	void *gp = (void *)GetGP();

	RestoreGP();
	result = USB_RC_UNKNOWN;
	if (usb_lock() == 0) {
		dev = get_device(dev_id);
		if (dev) {
			for (report = dev->reports; report; report = report->forw) {
				if (report->configuration == configuration && report->interface == interface) {
					if (data)
						*data = report->data;
					if (length)
						*length = report->length;
					result = USB_RC_OK;
					break;
				}
			}
		} else {
			result = USB_RC_BADDEV;
		}
		usb_unlock();
	} else {
		result = USB_RC_BADCONTEXT;
	}
	SetGP(gp);
	return result;
}

/* USBD worker threads and module parameters. */

#define WORKER_STACK 0x4000

extern struct _iop_library _exp_usbd;

typedef struct {
	char *prefix;
	int *first, *second;
} Option;

static Option options[] = {
	{ "dev=", &config.devices, NULL },
	{ "ed=", &config.endpoints, NULL },
	{ "gtd=", &config.gtds, NULL },
	{ "itd=", &config.itds, NULL },
	{ "ioreq=", &config.requests, NULL },
	{ "conf=", &config.config_size, NULL },
	{ "hub=", &config.hubs, NULL },
	{ "port=", &config.ports, NULL },
	{ "thpri=", &config.intr_priority, &config.callback_priority },
	{ "reportd=", &config.reports, NULL },
	{ NULL, NULL, NULL },
};

static int usb_interrupt(void *arg)
{
	Driver *state = arg;

	iSetEventFlag(state->intr_event, USB_EVENT);
	return 0;
}

static void interrupt_thread(void)
{
	u_long bits;

	while (1) {
		WaitEventFlag(driver.intr_event, USB_EVENT, WEF_OR | WEF_CLEAR, &bits);
		usb_lock();
		handle_interrupt();
		EnableIntr(INUM_USB);
		enable_interrupts();
		usb_unlock();
	}
}

static void callback_thread(void)
{
	int state;
	u_long bits;
	Request copy;
	Request *req;

	while (1) {
		WaitEventFlag(driver.callback_event, USB_EVENT, WEF_OR | WEF_CLEAR, &bits);
		while (1) {
			CpuSuspendIntr(&state);
			req = completed.head;
			if (req)
				REMOVE(completed.head, completed.tail, req);
			CpuResumeIntr(state);
			if (!req)
				break;
			/* The callback may submit a new request using this same slot. */
			bcopy(req, &copy, sizeof(copy));
			usb_lock();
			free_request(req);
			usb_unlock();
			if (copy.callback) {
				SetGP(copy.gp);
				copy.callback(copy.result, copy.count, copy.arg);
				RestoreGP();
			}
		}
	}
}

static void parse_option(Option *option, char *p)
{
	char *first;
	int value;

	value = 0;
	for (first = p; *p && *p != ','; p++) {
		if (*p < '0' || *p >= '9') /* NOTE: bug: both numbers reject the digit 9. */
			return;
		value = value * 10 + *p - '0';
	}
	if (option->second) {
		if (*p != ',')
			return;
	} else if (*p == ',') {
		return;
	}
	if (first < p++)
		*option->first = value;
	if (option->second) {
		char *second;

		value = 0;
		for (second = p; *p; p++) {
			if (*p < '0' || *p >= '9')
				return;
			value = value * 10 + *p - '0';
		}
		if (second < p)
			*option->second = value;
	}
}

int start(int argc, char **argv)
{
	int old;
	struct EventFlagParam event;
	struct ThreadParam thread;
	struct SemaParam sema;
	Option *opt;
	char *prefix, *arg;

	for (argc--, argv++; argc > 0; argc--, argv++) {
		for (opt = options; opt->prefix; opt++) {
			prefix = opt->prefix;
			arg = *argv;
			while (*prefix && *prefix == *arg) {
				prefix++;
				arg++;
			}
			if (!*prefix) {
				parse_option(opt, arg);
				break;
			}
		}
	}

	DisableIntr(INUM_USB, &old);
	if (RegisterIntrHandler(INUM_USB, HTYPE_C, usb_interrupt, &driver) != 0) {
		if (old == INUM_USB)
			EnableIntr(INUM_USB);
		return NO_RESIDENT_END;
	}
	if (RegisterLibraryEntries(&_exp_usbd) != 0)
		goto fail;

	sema.attr = SA_THPRI;
	sema.initCount = 1;
	sema.maxCount = 1;
	sema.option = 0;
	if ((driver.lock = CreateSema(&sema)) < 0)
		goto fail;

	event.attr = EA_SINGLE;
	event.initPattern = 0;
	event.option = 0;
	if ((driver.intr_event = CreateEventFlag(&event)) < 0)
		goto fail;
	thread.attr = TH_C;
	thread.entry = interrupt_thread;
	thread.stackSize = WORKER_STACK;
	thread.option = 0;
	thread.initPriority = config.intr_priority;
	if ((driver.intr_thread = CreateThread(&thread)) < 0)
		goto fail;
	if (StartThread(driver.intr_thread, 0) != 0)
		goto fail;

	event.attr = EA_SINGLE;
	event.initPattern = 0;
	event.option = 0;
	if ((driver.callback_event = CreateEventFlag(&event)) < 0)
		goto fail;
	thread.attr = TH_C;
	thread.entry = callback_thread;
	thread.stackSize = WORKER_STACK;
	thread.option = 0;
	thread.initPriority = config.callback_priority;
	if ((driver.callback_thread = CreateThread(&thread)) < 0)
		goto fail;
	if (StartThread(driver.callback_thread, 0) != 0)
		goto fail;
	if (usb_init() < 0)
		goto fail;
	EnableIntr(INUM_USB);
	return RESIDENT_END;

fail:
	if (driver.callback_thread > 0)
		DeleteThread(driver.callback_thread); /* NOTE: bug: threads already started cannot be deleted here */
	if (driver.callback_event > 0)
		DeleteEventFlag(driver.callback_event);
	if (driver.intr_thread > 0)
		DeleteThread(driver.intr_thread);
	if (driver.intr_event > 0)
		DeleteEventFlag(driver.intr_event);
	if (driver.lock > 0)
		DeleteSema(driver.lock);
	ReleaseIntrHandler(INUM_USB);
	return NO_RESIDENT_END;
}
