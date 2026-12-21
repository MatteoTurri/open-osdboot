/* USB host controller. */

#include "ohci.h"

/* Each USB address has a device slot. Slot zero is the root hub. */

Controller *hc = NULL;

Device *get_device(int id)
{
	Device *dev;

	if (id > 0 && id < config.devices) {
		dev = &hc->devices[id];
		if (!dev->parent)
			return NULL;
		else
			return dev;
	}
	return NULL;
}

Pipe *get_pipe(int id)
{
	Pipe *pipe;

	if (id >= 0 && id < config.endpoints) {
		pipe = &hc->pipes[id];
		if (!pipe->device)
			return NULL;
		else
			return pipe;
	}
	return NULL;
}

Device *root_device(void)
{
	return hc->root;
}

Device *alloc_device(Device *parent, int port)
{
	Device *dev = hc->free_devices;

	if (dev) {
		REMOVE(hc->free_devices, hc->last_device, dev);
		dev->pipes = dev->last_pipe = NULL;
		dev->driver = NULL;
		dev->state = DEVICE_IDLE;
		dev->resetting = 0;
		dev->children = dev->last_child = NULL;
		dev->parent = parent;
		dev->port = port;
		dev->priv = NULL;
		if (parent)
			APPEND(parent->children, parent->last_child, dev);
	}
	return dev;
}

int free_device(Device *dev)
{
	int id = dev - hc->devices;

	if (dev && id > 0 && id < config.devices) {
		APPEND(hc->free_devices, hc->last_device, dev);
		dev->parent = NULL;
	}
	return 0;
}

Request *alloc_request(void)
{
	Request *req = hc->free_requests;

	if (req)
		REMOVE(hc->free_requests, hc->last_request, req);
	return req;
}

int free_request(Request *req)
{
	int id = req - hc->requests;
	Request *p;

	if (!req)
		return 0;
	/* Devices and hubs also embed requests outside this pool. */
	if (id >= 0 && id < config.requests) {
		for (p = hc->free_requests; p; p = p->forw)
			if (p == req)
				break;
		if (!p) {
			req->busy = 0;
			APPEND(hc->free_requests, hc->last_request, req);
		}
	} else {
		req->busy = 0;
	}
	return 0;
}

Pipe *alloc_pipe(Device *dev, int aligned)
{
	Pipe *pipe = hc->free_pipes;

	if (pipe) {
		REMOVE(hc->free_pipes, hc->last_pipe, pipe);
		pipe->device = dev;
		pipe->requests = pipe->last_request = NULL;
		pipe->pending_next = pipe->pending_prev = NULL;
		pipe->queued = 0;
		pipe->aligned = aligned;
		APPEND(dev->pipes, dev->last_pipe, pipe);
	}
	return pipe;
}

Pipe *free_pipe(Device *dev, Pipe *pipe)
{
	int id = pipe - hc->pipes;

	if (pipe && id >= 0 && id < config.endpoints) {
		UNQUEUE(pipe);
		REMOVE(dev->pipes, dev->last_pipe, pipe);
		APPEND(hc->free_pipes, hc->last_pipe, pipe);
		pipe->device = NULL;
	}
	return NULL;
}

Gtd *alloc_gtd(void)
{
	Gtd *td = hc->free_gtd;

	if (td) {
		hc->free_gtd = td->next;
		td->next = NULL;
	}
	return td;
}

void free_gtd(Gtd *td)
{
	Gtd *p;

	if (!td)
		return;
	for (p = hc->free_gtd; p; p = p->next)
		if (td == p)
			return;
	td->next = hc->free_gtd;
	hc->free_gtd = td;
}

Itd *alloc_itd(void)
{
	Itd *td = hc->free_itd;

	if (td) {
		hc->free_itd = td->next;
		td->next = NULL;
	}
	return td;
}

void free_itd(Itd *td)
{
	Itd *p;

	if (!td)
		return;
	for (p = hc->free_itd; p; p = p->next)
		if (td == p)
			return;
	td->next = hc->free_itd;
	hc->free_itd = td;
}

/* Delays are relative to the preceding timer, in USB frames. */
int start_timer(Timer *timer, void (*callback)(void *), void *arg, int delay)
{
	Timer *p;

	if (timer->active)
		return -1;
	timer->active = 1;
	if (delay > 0)
		delay--;
	timer->callback = callback;
	timer->arg = arg;
	for (p = hc->timers; p; p = p->forw) {
		if (delay < p->delay)
			break;
		delay -= p->delay;
	}
	if (p) {
		if ((timer->back = p->back) != NULL)
			timer->back->forw = timer;
		else
			hc->timers = timer;
		timer->forw = p;
		p->back = timer;
		p->delay -= delay;
	} else {
		if ((timer->back = hc->last_timer) != NULL)
			timer->back->forw = timer;
		else
			hc->timers = timer;
		hc->last_timer = timer;
		timer->forw = NULL;
	}
	timer->delay = delay;
	hc->regs->enable = OHCI_SF;
	return 0;
}

int cancel_timer(Timer *timer)
{
	if (!timer->active)
		return -1;
	REMOVE(hc->timers, hc->last_timer, timer); /* NOTE: bug: next timer loses the remaining delay */
	timer->active = 0;
	timer->forw = timer->back = NULL;
	return 0;
}

void run_timers(void)
{
	Timer *timer = hc->timers;

	if (timer) {
		if (timer->delay > 0)
			timer->delay--;
		while ((timer = hc->timers) != NULL) {
			if (timer->delay > 0)
				break;
			if ((hc->timers = timer->forw) != NULL)
				timer->forw->back = NULL;
			else
				hc->last_timer = NULL;
			timer->forw = timer->back = NULL;
			timer->active = 0;
			timer->callback(timer->arg);
		}
	}
	if (!hc->timers)
		hc->regs->disable = OHCI_SF;
}

void link_endpoint(int index, Endpoint *ed)
{
	ed->next = hc->schedule[index].next;
	hc->schedule[index].next = ed;
}

void unlink_endpoint(int index, Endpoint *ed)
{
	Endpoint *p;

	for (p = &hc->schedule[index]; p->next; p = p->next) {
		if (p->next == ed) {
			p->next = ed->next;
			return;
		}
	}
}

/* OHCI endpoint and transfer descriptor queues. Each queue ends in a dummy TD. */

#define DEFAULT_PACKET  8
#define UNALIGNED_LIMIT 62
#define RELEASE_DELAY   200

Pipe *add_endpoint(Device *dev, UsbEndpointDescriptor *desc, int aligned)
{
	void *tail = NULL;
	int index = 0;
	Pipe *pipe;
	Endpoint *ed;
	int packet;

	pipe = alloc_pipe(dev, aligned);
	if (!pipe)
		return pipe;
	ed = pipe->ed;
	if (!desc) {
		ed->flags = ED_MAX_PACKET(DEFAULT_PACKET) | (dev->low_speed ? ED_LOW_SPEED : 0);
		index = PIPE_CONTROL;
	} else {
		packet = USB_MAX_PACKET_SIZE(desc);
		switch (desc->bmAttributes & USB_ENDPOINT_XFERTYPE_MASK) {
		case USB_ENDPOINT_XFER_CONTROL:
			index = PIPE_CONTROL;
			if (!aligned && packet > UNALIGNED_LIMIT)
				packet = UNALIGNED_LIMIT;
			break;
		case USB_ENDPOINT_XFER_ISOC:
			index = PIPE_ISOC;
			tail = alloc_itd();
			if (!tail) {
				return free_pipe(dev, pipe);
			}
			break;
		case USB_ENDPOINT_XFER_BULK:
			index = PIPE_BULK;
			if (!(desc->bEndpointAddress & USB_ENDPOINT_DIR_MASK) && !aligned && packet > UNALIGNED_LIMIT)
				packet = UNALIGNED_LIMIT;
			break;
		case USB_ENDPOINT_XFER_INT:
			/* The first node of each level represents intervals of 2^n frames. */
			if (desc->bInterval >= OHCI_PERIOD)
				index = OHCI_PERIOD - 1;
			else if (desc->bInterval >= 16)
				index = 15;
			else if (desc->bInterval >= 8)
				index = 7;
			else if (desc->bInterval >= 4)
				index = 3;
			else if (desc->bInterval >= 2)
				index = 1;
			else
				index = 0;
			if (!(desc->bEndpointAddress & USB_ENDPOINT_DIR_MASK) && !aligned && packet > UNALIGNED_LIMIT)
				packet = UNALIGNED_LIMIT;
			break;
		}
		{
			u_int flags = ED_MAX_PACKET(packet);
			u_int attributes, address, direction;

			if (index == PIPE_ISOC)
				flags |= ED_ISOC;
			attributes = flags;
			if (dev->low_speed)
				attributes |= ED_LOW_SPEED;
			flags = ED_NUMBER(desc->bEndpointAddress);
			address = dev->address & ED_ADDR_MASK;
			direction = desc->bEndpointAddress & USB_ENDPOINT_DIR_MASK ? flags | ED_IN : flags | ED_OUT;
			ed->flags = attributes | direction | address;
		}
	}
	pipe->schedule = index;
	if (!tail && !(tail = alloc_gtd())) {
		return free_pipe(dev, pipe);
	}
	ed->head = (u_int)tail;
	ed->tail = (u_int)tail;
	link_endpoint(index, ed);
	return pipe;
}

static void release_pipe(void *arg)
{
	Pipe *pipe = arg;
	Endpoint *ed = pipe->ed;
	Request *req;
	int i;

	if (pipe->schedule == PIPE_ISOC) {
		for (i = 0; i < config.itds; i++) {
			req = hc->itd_owner[i];
			if (req && req->pipe == pipe) {
				free_request(req);
				hc->itd_owner[i] = NULL;
				free_itd(&hc->itds[i]);
			}
		}
		free_itd((Itd *)ed->tail);
	} else {
		for (i = 0; i < config.gtds; i++) {
			req = hc->gtd_owner[i];
			if (req && req->pipe == pipe) {
				free_request(req);
				hc->gtd_owner[i] = NULL;
				free_gtd(&hc->gtds[i]);
			}
		}
		free_gtd((Gtd *)ed->tail);
	}
	ed->tail = 0;
	ed->head = 0;
	while ((req = pipe->requests) != NULL) {
		REMOVE(pipe->requests, pipe->last_request, req);
		free_request(req);
	}
	UNQUEUE(pipe);
	APPEND(hc->free_pipes, hc->last_pipe, pipe);
}

int remove_endpoint(Device *dev, Pipe *pipe)
{
	pipe->ed->flags |= ED_SKIP;
	unlink_endpoint(pipe->schedule, pipe->ed);
	REMOVE(dev->pipes, dev->last_pipe, pipe);
	pipe->device = NULL;
	start_timer(&pipe->timer, release_pipe, pipe, RELEASE_DELAY);
	return 0;
}

#define TD_CONTROL_DATA (TD_NOT_ACCESSED | TD_DATA1 | TD_NO_INTERRUPT | TD_ROUND)
#define TD_STATUS       (TD_NOT_ACCESSED | TD_DATA1)
#define TD_END(req) ((req)->buffer && (req)->length > 0 ? (u_int)(req)->buffer + (req)->length - 1 : 0)

int schedule_control(Pipe *pipe)
{
	Endpoint *ed = pipe->ed;
	Request *req;
	Gtd *setup, *data, *status, *tail;
	UsbDeviceRequest *packet;

	if (!ed->tail || (ed->head & ED_HALTED) || (ed->flags & ED_SKIP)) {
		UNQUEUE(pipe);
		return 0;
	}
	req = pipe->requests;
	if (!req) {
		UNQUEUE(pipe);
		return 0;
	}
	setup = (Gtd *)ed->tail;
	data = NULL;
	if (req->buffer && req->length > 0) {
		data = alloc_gtd();
		if (!data) {
			ENQUEUE(pipe, WAIT_GTD);
			return 0;
		}
	}
	status = alloc_gtd();
	tail = alloc_gtd();
	if (!status || !tail) {
		free_gtd(data);
		free_gtd(status);
		free_gtd(tail);
		ENQUEUE(pipe, WAIT_GTD);
		return 0;
	}
	REMOVE(pipe->requests, pipe->last_request, req);
	packet = &req->setup;
	setup->flags = TD_NOT_ACCESSED | TD_DATA0 | TD_NO_INTERRUPT;
	setup->current = (u_int)packet;
	setup->next = data ? data : status;
	setup->end = (u_int)packet + sizeof(req->setup) - 1;
	hc->gtd_owner[setup - hc->gtds] = req;
	if (data) {
		data->flags = TD_CONTROL_DATA | (!(packet->requesttype & USB_DIR_IN) ? TD_OUT : TD_IN);
		data->current = (u_int)req->buffer;
		data->next = status;
		data->end = (u_int)req->buffer + req->length - 1;
		hc->gtd_owner[data - hc->gtds] = req;
	}
	status->flags = TD_STATUS | (!(packet->requesttype & USB_DIR_IN) ? TD_IN : TD_OUT);
	status->current = 0;
	status->next = tail;
	status->end = 0;
	hc->gtd_owner[status - hc->gtds] = req;
	ed->tail = (u_int)tail;
	hc->regs->command |= OHCI_CLF;
	if (!pipe->requests)
		UNQUEUE(pipe);
	return 1;
}

int schedule_isochronous(Pipe *pipe)
{
	Endpoint *ed = pipe->ed;
	Request *req;
	Itd *td, *tail;
	u_short frame;

	if (!ed->tail || (ed->head & ED_HALTED) || (ed->flags & ED_SKIP)) {
		UNQUEUE(pipe);
		return 0;
	}
	req = pipe->requests;
	if (!req) {
		UNQUEUE(pipe);
		return 0;
	}
	td = (Itd *)ed->tail;
	tail = alloc_itd();
	if (!tail) {
		ENQUEUE(pipe, WAIT_ITD);
		return 0;
	}
	REMOVE(pipe->requests, pipe->last_request, req);
	if (ED_POINTER(ed->head) == ed->tail)
		frame = hc->hcca->frame + 2;
	else
		frame = pipe->frame;
	frame += (u_int)req->option;
	pipe->frame = frame + 1;
	td->flags = TD_NOT_ACCESSED | frame;
	td->page = (u_int)req->buffer & ~OHCI_OFFSET;
	td->next = tail;
	td->end = TD_END(req);
	td->packets[0] = ((u_int)req->buffer & OHCI_OFFSET) | ITD_NOT_ACCESSED;
	hc->itd_owner[td - hc->itds] = req;
	ed->tail = (u_int)tail;
	if (!pipe->requests)
		UNQUEUE(pipe);
	return 1;
}

int schedule_data(Pipe *pipe)
{
	Endpoint *ed = pipe->ed;
	Request *req;
	Gtd *td, *tail;

	if (!ed->tail || (ed->head & ED_HALTED) || (ed->flags & ED_SKIP)) {
		UNQUEUE(pipe);
		return 0;
	}
	req = pipe->requests;
	if (!req) {
		UNQUEUE(pipe);
		return 0;
	}
	td = (Gtd *)ed->tail;
	tail = alloc_gtd();
	if (!tail) {
		ENQUEUE(pipe, WAIT_GTD);
		return 0;
	}
	REMOVE(pipe->requests, pipe->last_request, req);
	td->flags = TD_NOT_ACCESSED | TD_IN | TD_OUT | TD_ROUND;
	td->current = (u_int)req->buffer;
	td->next = tail;
	td->end = TD_END(req);
	hc->gtd_owner[td - hc->gtds] = req;
	ed->tail = (u_int)tail;
	if (pipe->schedule == PIPE_BULK)
		hc->regs->command |= OHCI_BLF;
	if (!pipe->requests)
		UNQUEUE(pipe);
	return 1;
}

/* Root hub and OHCI completion processing. */

#define PORT_CHANGES (0x1f << C_PORT_CONNECTION)

int schedule_pipe(Pipe *pipe)
{
	if (pipe->schedule == PIPE_CONTROL)
		return schedule_control(pipe);
	if (pipe->schedule == PIPE_ISOC)
		return schedule_isochronous(pipe);
	return schedule_data(pipe);
}

/* Only one device may use address zero at a time. */
int reset_device(Device *dev)
{
	if (hc->resetting) {
		dev->state = DEVICE_WAIT_RESET;
		return 0;
	}
	hc->resetting = 1;
	dev->state = DEVICE_RESETTING;
	dev->resetting = 1;
	if (dev->parent == hc->root)
		hc->regs->ports[dev->port - 1] = 1 << PORT_RESET;
	else
		hub_port_reset(dev);
	return 1;
}

static int reset_waiting(Device *parent)
{
	Device *dev;

	for (dev = parent->children; dev; dev = dev->forw) {
		if (dev->state == DEVICE_WAIT_RESET) {
			reset_device(dev);
			return 1;
		}
		if (dev->children && (dev->state == DEVICE_ADDRESSED || dev->state == DEVICE_READY)) {
			if (reset_waiting(dev))
				return 1;
		}
	}
	return 0;
}

int reset_done(Device *dev)
{
	hc->resetting = 0;
	dev->resetting = 0;
	reset_waiting(hc->root);
	return 0;
}

static void reset_port(void *arg)
{
	reset_device(arg);
}

static int root_change(void)
{
	Device *dev, *next;
	volatile u_int *port = hc->regs->ports;
	u_int status;

	for (dev = hc->root->children; dev; dev = next, port++) {
		next = dev->forw;
		status = *port;
		*port = PORT_CHANGES;
		if (!(status & (1 << PORT_CONNECTION))) {
			disconnect_device(dev);
			continue;
		}
		if (dev->state >= DEVICE_DEBOUNCE && (status & (1 << C_PORT_CONNECTION)))
			disconnect_device(dev);
		switch (dev->state) {
		case DEVICE_IDLE:
			if (status & (1 << PORT_CONNECTION)) { /* redundant as written */
				dev->state = DEVICE_DEBOUNCE;
				start_timer(&dev->timer, reset_port, dev, CONNECT_DELAY);
			}
			break;
		case DEVICE_RESETTING:
			if (!(status & (1 << PORT_RESET))) {
				dev->state = DEVICE_ADDRESSING;
				dev->low_speed = (status & (1 << PORT_LOW_SPEED)) != 0;
				if (add_endpoint(dev, NULL, 0))
					set_address(dev);
			}
			break;
		}
	}
	return 0;
}

static void resume_general(void)
{
	Pipe *pipe;

	if (hc->free_gtd) {
		for (pipe = hc->pending; pipe; pipe = pipe->pending_next) {
			if (pipe->queued == WAIT_GTD) {
				schedule_pipe(pipe);
				break;
			}
		}
	}
}

/* The same request can own all three stages of a control transfer. */
#define TAKE_REQUEST(slot) ({ \
    Request **owner = &(slot); \
    Request *request = *owner; \
    *owner = NULL; \
    request; \
})

#define FINISH_REQUESTS(queue, req, following) { \
	for (req = (queue).head; req; req = following) { \
		req->busy = 0; \
		following = req->forw; \
		if (!req->pipe->device) \
			free_request(req); \
		else if (req->complete) \
			req->complete(req); \
	} \
}

static void complete_general(Gtd *td)
{
	RequestQueue done;
	Request *req, *next;
	Gtd *following;
	Endpoint *ed;
	u_int flags, current, end, result;

	done.head = done.tail = NULL;
	flags = td->flags;
	current = td->current;
	end = td->end;
	req = TAKE_REQUEST(hc->gtd_owner[td - hc->gtds]);
	result = flags >> 28;
	if (!req)
		return;
	free_gtd(td);
	if (end && (flags & TD_DIRECTION))
		req->count = current ? current - (u_int)req->buffer : req->length;
	if (!req->result)
		req->result = result;
	if (result || (td->flags & TD_NO_INTERRUPT) != TD_NO_INTERRUPT)
		APPEND(done.head, done.tail, req);
	if (result && ((ed = req->pipe->ed)->head & ED_HALTED)) {
		for (td = (Gtd *)ED_POINTER(ed->head); td && td != (Gtd *)ed->tail; td = following) {
			following = td->next;
			free_gtd(td);
			req = TAKE_REQUEST(hc->gtd_owner[td - hc->gtds]);
			if (req) {
				for (next = done.head; next; next = next->forw)
					if (next == req)
						break;
				if (!next) {
					req->result = USB_RC_ABORTED;
					APPEND(done.head, done.tail, req);
				}
			}
		}
		ed->head = ed->tail;
	}
	FINISH_REQUESTS(done, req, next);
	resume_general();
}

static void resume_isochronous(void)
{
	Pipe *pipe;

	if (hc->free_itd) {
		for (pipe = hc->pending; pipe; pipe = pipe->pending_next) {
			if (pipe->queued == WAIT_ITD) {
				schedule_pipe(pipe);
				break;
			}
		}
	}
}

static void complete_isochronous(Itd *td)
{
	RequestQueue done;
	Request *req, *next;
	Itd *following;
	Endpoint *ed;
	u_int result, condition, size;

	done.head = done.tail = NULL;
	result = td->flags >> 28;
	condition = td->packets[0] >> 12;
	size = td->packets[0] & 0x7ff;
	req = TAKE_REQUEST(hc->itd_owner[td - hc->itds]);
	if (!req)
		return;
	free_itd(td);
	req->count = 0;
	req->result = result | (condition << 4);
	if (!result && (!condition || condition == USB_RC_DATAUNDER)) {
		if ((req->pipe->ed->flags & (ED_IN | ED_OUT)) == ED_IN)
			req->count = size;
		else
			req->count = req->length;
	}
	APPEND(done.head, done.tail, req);
	ed = req->pipe->ed;
	if (ed->head & ED_HALTED) {
		for (td = (Itd *)ED_POINTER(ed->head); td && td != (Itd *)ed->tail; td = following) {
			following = td->next;
			free_itd(td);
			req = TAKE_REQUEST(hc->itd_owner[td - hc->itds]);
			if (req) {
				for (next = done.head; next; next = next->forw)
					if (next == req)
						break;
				if (!next) {
					req->result = USB_RC_ABORTED;
					APPEND(done.head, done.tail, req);
				}
			}
		}
		ed->head = ed->tail;
	}
	FINISH_REQUESTS(done, req, next);
	resume_isochronous();
}

int handle_interrupt(void)
{
	volatile OhciRegs *regs = hc->regs;
	volatile Hcca *hcca = hc->hcca;
	u_int pending;
	Gtd *td, *next, *list;

	hc->interrupts++;
	pending = regs->status & regs->enable;
	if (pending & OHCI_SO) {
		regs->status |= OHCI_SO;
		pending &= ~OHCI_SO;
		hc->overruns++;
	}
	td = (Gtd *)ED_POINTER(hcca->done);
	if (td) {
		hcca->done = 0;
		regs->status |= OHCI_WDH;
		/* OHCI reports completions in reverse order. Both TD types share the link. */
		list = NULL;
		while (td) {
			next = td;
			td = next->next;
			next->next = list;
			list = next;
		}
		while (list) {
			next = list->next;
			if (list >= hc->gtds && list < hc->gtd_end)
				complete_general(list);
			else if ((Itd *)list >= hc->itds && (Itd *)list < hc->itd_end)
				complete_isochronous((Itd *)list);
			list = next;
		}
		pending &= ~OHCI_WDH;
		hc->writebacks++;
	}
	if (pending & OHCI_SF) {
		regs->status |= OHCI_SF;
		run_timers();
		pending &= ~OHCI_SF;
		hc->frames++;
	}
	if (pending & OHCI_RD) {
		regs->status |= OHCI_RD;
		pending &= ~OHCI_RD;
		hc->resumes++;
	}
	if (pending & OHCI_UE) {
		regs->status |= OHCI_UE;
		pending &= ~OHCI_UE;
		hc->errors++;
	}
	if (pending & OHCI_FNO) {
		regs->status |= OHCI_FNO;
		pending &= ~OHCI_FNO;
		hc->overflows++;
	}
	if (pending & OHCI_RHSC) {
		regs->status |= OHCI_RHSC;
		root_change();
		pending &= ~OHCI_RHSC;
		hc->changes++;
	}
	if (pending & OHCI_OC) {
		regs->status |= OHCI_OC;
		pending &= ~OHCI_OC;
		hc->ownership++;
	}
	if (pending & ~OHCI_MIE)
		regs->disable = pending;
	return 0;
}

/* Host controller reset, schedule setup and memory pools. */

#define USB_BUS_CTRL      (*(volatile u_int *)0xbf801570)
#define USB_BUS_ENABLE    (1 << 27)
#define USB_PORT_CTRL     (*(volatile u_int *)0xbf801680)
#define RESET_TIMEOUT     1000
#define HCCA_ALIGNMENT    256
#define ITD_ALIGNMENT     32
#define UNCACHED(ptr)     (PHYS(ptr) | 0xa0000000)
#define OHCI_FRAME_INTERVAL 11999
#define OHCI_FSMPS        (((OHCI_FRAME_INTERVAL - 210) * 6) / 7)
#define OHCI_PERIODIC_START (OHCI_FRAME_INTERVAL * 9 / 10)
#define OHCI_OPERATIONAL  0x80
#define OHCI_LISTS        0x3c
#define OHCI_CBSR         3

/* Wait for a read across the IOP bus before polling the controller again. */
#define BUS_DELAY(n) { \
    int count = (n); \
    do { __asm__ volatile ("lw $0, 0xbfc00000"); } while (count-- > 0); \
}

void enable_interrupts(void)
{
	volatile OhciRegs *regs = hc->regs;

	regs->disable = OHCI_MIE;
	BUS_DELAY(0);
	regs->enable = OHCI_MIE;
}

static int reset_controller(volatile OhciRegs *regs)
{
	int i = 0;

	regs->disable = ~0U;
	regs->command = OHCI_HCR;
	regs->control = 0;
	while (regs->command & OHCI_HCR) {
		if (++i >= RESET_TIMEOUT)
			return -1;
		BUS_DELAY(0);
	}
	return 0;
}

int init_controller(void)
{
	volatile OhciRegs *regs = OHCI_BASE;
	Hcca *hcca;
	u_char *cursor;
	Itd *itd;
	Gtd *gtd;
	Endpoint *ed, *schedule;
	Controller *controller;
	Pipe *pipe;
	Device *dev;
	Request *req;
	Request **itd_owner, **gtd_owner;
	u_char *descriptors;
	int size, i, slot;

	if (reset_controller(OHCI_BASE) < 0)
		return -1;
	USB_BUS_CTRL |= USB_BUS_ENABLE;
	USB_PORT_CTRL = 1;

	/* Hardware tables first, then the software state and descriptor storage. */
	size = sizeof(Hcca) + ITD_ALIGNMENT - sizeof(Config *) + config.itds * sizeof(Itd) + config.gtds * sizeof(Gtd)
	    + config.endpoints * sizeof(Endpoint) + OHCI_ED_COUNT * sizeof(Endpoint) + sizeof(Controller)
	    + config.endpoints * sizeof(Pipe) + config.devices * sizeof(Device) + config.requests * sizeof(Request)
	    + config.itds * sizeof(Request *) + config.gtds * sizeof(Request *) + config.config_size * config.devices;
	cursor = usb_alloc(size);
	if (!cursor)
		return -1;
	if ((u_int)cursor & (HCCA_ALIGNMENT - 1)) {
		usb_free(cursor);
		return -1;
	}
	bzero(cursor, size);

	hcca = (Hcca *)cursor;
	itd = (Itd *)(((u_int)(cursor + sizeof(Hcca)) + ITD_ALIGNMENT - sizeof(Config *) - 1) & -ITD_ALIGNMENT);
	cursor = (u_char *)itd + config.itds * sizeof(Itd);
	gtd = (Gtd *)cursor;
	cursor += config.gtds * sizeof(Gtd);
	ed = (Endpoint *)cursor;
	cursor += config.endpoints * sizeof(Endpoint);
	schedule = (Endpoint *)cursor;
	cursor += OHCI_ED_COUNT * sizeof(Endpoint);
	controller = (Controller *)cursor;
	cursor += sizeof(Controller);
	pipe = (Pipe *)cursor;
	cursor += config.endpoints * sizeof(Pipe);
	dev = (Device *)cursor;
	cursor += config.devices * sizeof(Device);
	req = (Request *)cursor;
	cursor += config.requests * sizeof(Request);
	itd_owner = (Request **)cursor;
	cursor += config.itds * sizeof(Request *);
	gtd_owner = (Request **)cursor;
	descriptors = (u_char *)(gtd_owner + config.gtds);

	hc = controller;
	config.controller = controller;
	config.allocated += size;
	/* The last reserved word before the ITDs points back to the configuration. */
	((Config **)itd)[-1] = &config;
	hc->regs = regs;
	hc->hcca = (Hcca *)UNCACHED(hcca);
	hc->schedule = schedule;
	hc->itd_owner = itd_owner;
	hc->gtd_owner = gtd_owner;
	hc->pipes = pipe;
	for (i = 0; i < config.endpoints; pipe++, i++) {
		pipe->id = i;
		pipe->ed = ed++;
		APPEND(hc->free_pipes, hc->last_pipe, pipe);
	}
	hc->pending = hc->last_pending = NULL;
	hc->devices = dev;
	for (i = 0; i < config.devices; dev++, i++) {
		dev->id = dev->address = i;
		dev->descriptors = descriptors;
		descriptors += config.config_size;
		APPEND(hc->free_devices, hc->last_device, dev);
	}
	hc->root = alloc_device(NULL, 0);
	dev = hc->root;
	alloc_device(dev, 1);
	dev = hc->root;
	alloc_device(dev, 2);

	hc->requests = req;
	for (i = 0; i < config.requests; req++, i++) {
		req->id = i;
		APPEND(hc->free_requests, hc->last_request, req);
	}
	hc->free_gtd = gtd;
	hc->gtds = gtd;
	hc->gtd_end = gtd + config.gtds;
	for (i = 0; i < config.gtds - 1; gtd++, i++)
		gtd->next = gtd + 1;
	hc->free_itd = itd;
	hc->itds = itd;
	hc->itd_end = itd + config.itds;
	for (i = 0; i < config.itds - 1; itd++, i++)
		itd->next = itd + 1;

	/* Reverse the five frame bits so each level is visited at regular intervals. */
	ed = schedule;
	for (i = 0; i < PIPE_CONTROL; ed++, i++) {
		ed->flags = ED_SKIP;
		ed->next = i > 0 ? &schedule[(i - 1) >> 1] : NULL;
		slot = i - (OHCI_PERIOD - 1);
		if (slot >= 0) {
			int frame =
			    ((slot & 1) << 4) + ((slot & 2) << 2) + (slot & 4) + ((slot & 8) >> 2) + ((slot & 16) >> 4);

			hcca->interrupt[frame] = ed;
		}
	}
	ed->flags = ED_SKIP;
	regs->control_head = ed++;
	ed->flags = ED_SKIP;
	regs->bulk_head = ed++;
	ed->flags = ED_SKIP;
	/* Isochronous transfers follow the root of the periodic tree. */
	schedule->next = ed++;
	regs->hcca = hcca;
	regs->interval = (OHCI_FSMPS << 16) | OHCI_FRAME_INTERVAL;
	regs->periodic_start = OHCI_PERIODIC_START;
	regs->enable = OHCI_MIE | OHCI_RHSC | OHCI_FNO | OHCI_UE | OHCI_WDH | OHCI_SO;
	regs->control |= OHCI_OPERATIONAL | OHCI_LISTS | OHCI_CBSR;
	return 0;
}
