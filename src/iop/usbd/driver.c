/* Device enumeration and logical drivers. */

#include <stdio.h>
#include <sysmem.h>
#include "ohci.h"

/* The defaults of the options dev= to port=, thpri= and reportd=. */
Config config = { 32, 64, 128, 128, 256, 512, 8, 8, 0, 30, 36, 0, NULL };

/* Collect string indices and HID report lengths from a descriptor stream. */

#define HID_HEADER_SIZE 6
#define HID_ENTRY_SIZE  3

static int mark_string(Device *dev, int index)
{
	int byte = index >> 3;
	int bit = 1 << (index & 7);

	if (dev->strings[byte] & bit)
		return 0;
	dev->strings[byte] |= bit;
	return 1;
}

int scan_reports(Device *dev, u_char *p, u_char *end)
{
	int configuration = 0, interface = 0;
	int count = 0;
	int length, remaining;

	dev->reports = NULL;
	dev->last_report = NULL;
	for (; p < end; p += length) {
		length = p[0];
		if (length < 2 || end - p < length)
			break;
		remaining = length;
		switch (p[1]) {
		case USB_DT_DEVICE: {
			UsbDeviceDescriptor *desc = (UsbDeviceDescriptor *)p;

			if ((remaining -= sizeof(*desc)) >= 0) {
				count += mark_string(dev, desc->iManufacturer);
				count += mark_string(dev, desc->iProduct);
				count += mark_string(dev, desc->iSerialNumber);
			}
			break;
		}
		case USB_DT_CONFIG: {
			UsbConfigDescriptor *desc = (UsbConfigDescriptor *)p;

			if ((remaining -= sizeof(*desc)) >= 0) {
				count += mark_string(dev, desc->iConfiguration);
				configuration = desc->bConfigurationValue;
			}
			break;
		}
		case USB_DT_INTERFACE: {
			UsbInterfaceDescriptor *desc = (UsbInterfaceDescriptor *)p;

			if ((remaining -= sizeof(*desc)) >= 0) {
				count += mark_string(dev, desc->iInterface);
				interface = desc->bInterfaceNumber;
			}
			break;
		}
		case USB_DT_ENDPOINT:
		case USB_DT_STRING:
			break;
		case USB_DT_HID: {
			int offset, i;
			u_char *hid = p;

			for (i = 0; i < hid[5]; i++) { /* NOTE: bug: count unchecked against descriptor length */
				offset = HID_HEADER_SIZE + i * HID_ENTRY_SIZE;
				if (hid[offset] == USB_DT_REPORT) {
					int size = hid[offset + 1] + (hid[offset + 2] << 8);
					Report *report;
					int state;

					CpuSuspendIntr(&state);
					report = AllocSysMemory(ALLOC_FIRST, size + sizeof(*report), NULL);
					CpuResumeIntr(state);
					report->configuration =
					    configuration; /* NOTE: bug: allocation can leave report null */
					report->interface = interface;
					report->length = size;
					APPEND(dev->reports, dev->last_report, report);
				}
			}
			break;
		}
		}
	}
	return count;
}

/* Logical device drivers and requests on their endpoints. */

static struct {
	sceUsbdLddOps *head, *tail;
} drivers = { NULL, NULL };
static struct {
	sceUsbdLddOps *driver;
	int reserved; /* unused, but part of the layout */
} fallback = { NULL, 2 };

/* A driver may call back into usbd while probing or attaching. */
int call_driver(int (*callback)(int), int id, void *gp)
{
	int result;

	if (!callback)
		return 0;
	usb_unlock();
	SetGP(gp);
	result = callback(id);
	RestoreGP();
	usb_lock();
	return result;
}

static void probe_children(Device *parent, sceUsbdLddOps *ldd)
{
	Device *dev;

	for (dev = parent->children; dev; dev = dev->forw) {
		if (dev->state != DEVICE_ADDRESSED && dev->state != DEVICE_READY)
			continue;
		if (dev->driver) {
			if (dev->children)
				probe_children(dev, ldd);
		} else if (call_driver(ldd->probe, dev->id, ldd->gp)) {
			dev->driver = ldd;
			call_driver(ldd->attach, dev->id, ldd->gp);
		}
	}
}

#define INVALID_LDD(ldd) ((ldd)->forw || (ldd)->back || !(ldd)->name || (ldd)->reserved[0] || (ldd)->reserved[1])

int register_ldd(sceUsbdLddOps *ldd, void *gp)
{
	if (INVALID_LDD(ldd))
		return USB_RC_BADDRIVER;
	if (drivers.head == ldd)
		return USB_RC_BUSY;
	ldd->gp = gp;
	APPEND(drivers.head, drivers.tail, ldd);
	if (ldd->probe)
		probe_children(root_device(), ldd);
	return USB_RC_OK;
}

int register_autoloader(sceUsbdLddOps *ldd, void *gp)
{
	if (INVALID_LDD(ldd))
		return USB_RC_BADDRIVER;
	if (fallback.driver)
		return USB_RC_BUSY;
	ldd->gp = gp;
	fallback.driver = ldd;
	if (ldd->probe)
		probe_children(root_device(), ldd);
	return USB_RC_OK;
}

static void release_driver(Device *dev, sceUsbdLddOps *ldd)
{
	Pipe *pipe, *next;
	Device *child;

	if (ldd == dev->driver) {
		/* Leave the default control pipe open. */
		if ((pipe = dev->pipes) != NULL) {
			for (pipe = pipe->forw; pipe; pipe = next) {
				next = pipe->forw;
				remove_endpoint(dev, pipe);
			}
		}
		dev->driver = NULL;
		dev->priv = NULL;
	}
	for (child = dev->children; child; child = child->forw)
		release_driver(child, ldd);
}

int unregister_ldd(sceUsbdLddOps *ldd)
{
	sceUsbdLddOps *p;

	for (p = drivers.head; p; p = p->forw)
		if (p == ldd)
			break;
	if (!p)
		return USB_RC_BADDRIVER;
	REMOVE(drivers.head, drivers.tail, ldd);
	release_driver(root_device(), ldd);
	return USB_RC_OK;
}

int unregister_autoloader(void)
{
	fallback.driver = NULL;
	return USB_RC_OK;
}

void *scan_descriptor(int id, void *ptr, u_char type)
{
	Device *dev = get_device(id);
	u_char *p, *end;

	if (!dev)
		return NULL;
	if (ptr)
		p = (u_char *)ptr + *(u_char *)ptr;
	else
		p = dev->descriptors;
	end = dev->end;
	while (p[0] >= 2 && p < end) { /* NOTE: bug: the length byte is read before checking the end. */
		if (!type || p[1] == type)
			return p;
		p += p[0];
	}
	return NULL;
}

int device_location(Device *dev, u_char *path)
{
	u_char ports[16];
	int depth, i;
	Device *root = root_device();

	/* Walk up to the root, then return the port numbers in root-first order. */
	depth = 0;
	if (dev != root) {
		u_char *reverse = ports;

next_port:
		if (depth >= USB_MAX_PATH - 1)
			return USB_RC_BADHUBDEPTH;
		reverse[depth++] = dev->port;
		dev = dev->parent;
		if (dev != root)
			goto next_port;
	}
	if (depth >= USB_MAX_PATH - 1)
		return USB_RC_BADHUBDEPTH;
	for (i = 0; i < USB_MAX_PATH; i++)
		path[i] = i < depth ? ports[depth - i - 1] : 0;
	return USB_RC_OK;
}

Pipe *open_pipe(Device *dev, UsbEndpointDescriptor *desc, int aligned)
{
	if (!dev->parent)
		return NULL;
	return desc ? add_endpoint(dev, desc, aligned) : dev->pipes;
}

int close_pipe(Pipe *pipe)
{
	Device *dev = pipe->device;

	if (dev->pipes == pipe)
		return USB_RC_OK;
	return remove_endpoint(dev, pipe);
}

int submit_request(Pipe *pipe, Request *req, void *buf, int len, Completion done)
{
	if (!pipe->device || req->busy)
		return USB_RC_BUSY;
	req->busy = 1;
	req->pipe = pipe;
	req->buffer = buf;
	req->length = len;
	req->complete = done;
	req->result = USB_RC_OK;
	APPEND(pipe->requests, pipe->last_request, req);
	schedule_pipe(pipe);
	return USB_RC_OK;
}

int control_request(Pipe *pipe, Request *req, u_char type, u_char request, u_short value, u_short index, u_short length,
    void *buf, Completion done)
{
	UsbDeviceRequest *setup = &req->setup;

	if (req->busy)
		return USB_RC_BUSY;
	setup->requesttype = type;
	setup->request = request;
	setup->value = value;
	setup->index = index;
	setup->length = length;
	return submit_request(pipe, req, buf, length, done);
}

void attach_device(Device *dev)
{
	sceUsbdLddOps *ldd;

	dev->state = DEVICE_READY;
	for (ldd = drivers.head; ldd; ldd = ldd->forw)
		if (call_driver(ldd->probe, dev->id, ldd->gp))
			goto attach;
	ldd = fallback.driver;
	if (!ldd || !call_driver(ldd->probe, dev->id, ldd->gp))
		return;
attach:
	dev->driver = ldd;
	call_driver(ldd->attach, dev->id, ldd->gp);
}

static void report_done(Request *req)
{
	Device *dev = req->pipe->device;

	dev->current_report = dev->current_report->forw;
	if (!dev->current_report)
		attach_device(dev);
	else
		read_report(req);
}

void read_report(Request *req)
{
	Pipe *pipe = req->pipe;
	Device *dev = pipe->device;

	control_request(pipe, &dev->request, USB_DIR_IN | USB_RECIP_INTERFACE, USB_REQ_GET_DESCRIPTOR,
	    USB_DT_REPORT << 8, dev->current_report->interface, dev->current_report->length, dev->current_report->data,
	    report_done);
}

/* Address assignment and descriptor reads on the default control pipe. */

#define ADDRESS_DELAY       20
#define ADDRESS_DELAY_MAX   (ADDRESS_DELAY << 6)
#define ADDRESS_SETTLE      5
#define DEVICE_PREFIX       8
#define CONFIG_PREFIX       4
#define CONFIG_LENGTH(p)    ((p)[2] + ((p)[3] << 8))

static void read_device(Request *req);

static void retry_device(Device *dev, Pipe *pipe)
{
	remove_endpoint(dev, pipe);
	reset_done(dev);
	reset_device(dev);
}

/* Read wTotalLength first, then fetch the entire configuration. */
static void read_config(Request *req)
{
	Pipe *pipe = req->pipe;
	Device *dev = pipe->device;
	UsbDeviceDescriptor *desc = (UsbDeviceDescriptor *)dev->descriptors;
	int index, full, length;
	u_char *p;

	if (dev->config_step > 0 && req->result) {
		retry_device(dev, pipe);
		return;
	}
	index = dev->config_step++;
	full = index & 1;
	index >>= 1;
	if (index > 0 && !full) {
		p = dev->end;
		length = CONFIG_LENGTH(p);
		dev->end += length;
	}
	p = dev->end;
	length = full ? CONFIG_LENGTH(p) : CONFIG_PREFIX;
	if (dev->descriptors + config.config_size < p + length)
		return;
	if (index < desc->bNumConfigurations) {
		control_request(pipe, &dev->request, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, (USB_DT_CONFIG << 8) | index,
		    0, length, p, read_config);
		return;
	}
	dev->reports = NULL;
	if (config.reports) {
		dev->string_count = scan_reports(dev, dev->descriptors, dev->end);
		if (dev->reports) {
			dev->current_report = dev->reports;
			read_report(req);
			return;
		}
	}
	attach_device(dev);
}

static void device_done(Request *req)
{
	Pipe *pipe = req->pipe;
	Device *dev = pipe->device;
	Endpoint *ed = pipe->ed;
	UsbDeviceDescriptor *desc = (UsbDeviceDescriptor *)dev->descriptors;

	if (req->result) {
		retry_device(dev, pipe);
	} else if ((u_int)req->count < sizeof(*desc)) {
		ed->flags = (ed->flags & ~ED_MAX_PACKET_MASK) | ED_MAX_PACKET(desc->bMaxPacketSize0);
		req->length = sizeof(*desc);
		read_device(req);
	} else {
		dev->config_step = 0;
		dev->end += sizeof(*desc);
		read_config(req);
	}
}

static void read_device(Request *req)
{
	Pipe *pipe = req->pipe;
	Device *dev = pipe->device;
	u_char *buf = dev->descriptors;

	dev->end = buf;
	control_request(pipe, &dev->request, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, USB_DT_DEVICE << 8, 0, req->length,
	    buf, device_done);
}

static void address_settled(void *arg)
{
	Request *req = arg;

	req->length = DEVICE_PREFIX;
	read_device(req);
	reset_done(req->pipe->device);
}

static void send_address(void *arg);

static void address_done(Request *req)
{
	Pipe *pipe = req->pipe;
	Device *dev = pipe->device;

	if (req->result == USB_RC_NORESPONSE) {
		dev->retry_delay *= 2;
		if (dev->retry_delay <= ADDRESS_DELAY_MAX)
			start_timer(&dev->timer, send_address, pipe, dev->retry_delay | 1);
		else
			retry_device(dev, pipe);
		return;
	}
	pipe->ed->flags |= dev->address & ED_ADDR_MASK;
	dev->state = DEVICE_ADDRESSED;
	start_timer(&dev->timer, address_settled, req, ADDRESS_SETTLE);
}

static void send_address(void *arg)
{
	Pipe *pipe = arg;
	Device *dev = pipe->device;

	control_request(pipe, &dev->request, USB_DIR_OUT, USB_REQ_SET_ADDRESS, dev->address, 0, 0, NULL, address_done);
}

int set_address(Device *dev)
{
	Pipe *pipe = dev->pipes;

	dev->retry_delay = ADDRESS_DELAY;
	start_timer(&dev->timer, send_address, pipe, dev->retry_delay + 1);
	return 0;
}

int disconnect_device(Device *dev)
{
	Device *child;
	Report *report;
	Pipe *pipe;
	int state;

	if (dev->state != DEVICE_IDLE) {
		dev->state = DEVICE_IDLE;
		if (dev->driver)
			call_driver(dev->driver->detach, dev->id, dev->driver->gp);
		dev->driver = NULL;
		if (dev->timer.active)
			cancel_timer(&dev->timer);
		while ((pipe = dev->pipes) != NULL)
			remove_endpoint(dev, pipe);
		while ((report = dev->reports) != NULL) {
			REMOVE(dev->reports, dev->last_report, report);
			CpuSuspendIntr(&state);
			FreeSysMemory(report);
			CpuResumeIntr(state);
		}
		while ((child = dev->children) != NULL) {
			REMOVE(dev->children, dev->last_child, child);
			disconnect_device(child);
			free_device(child);
		}
		dev->request.busy = 0;
	}
	if (dev->resetting)
		reset_done(dev);
	return 0;
}

int usb_init(void)
{
	printf("USB Driver (%s)", usb_version);
	printf("\n");
	if (init_controller() < 0)
		return -1;
	if (init_hubs() < 0)
		return -1;
	return 0;
}
