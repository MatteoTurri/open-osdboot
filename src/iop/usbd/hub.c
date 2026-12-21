/* The built-in hub driver serializes class requests on endpoint zero. */

#include <stdio.h>
#include "ohci.h"

#define HUB_IN      (USB_DIR_IN | USB_TYPE_CLASS | USB_RECIP_DEVICE)
#define HUB_OUT     (USB_DIR_OUT | USB_TYPE_CLASS | USB_RECIP_DEVICE)
#define PORT_IN     (USB_DIR_IN | USB_TYPE_CLASS | USB_RECIP_OTHER)
#define PORT_OUT    (USB_DIR_OUT | USB_TYPE_CLASS | USB_RECIP_OTHER)
#define C_HUB_LOCAL_POWER  0
#define C_HUB_OVER_CURRENT 1
#define HUB_MAX_PORTS 127
#define HUB_MASK_SIZE ((HUB_MAX_PORTS + 8) / 8)

typedef struct {
	u_char length, type, ports, characteristics[2], power_delay, current;
	u_char removable[HUB_MASK_SIZE], power_mask[HUB_MASK_SIZE];
} HubDescriptor;

typedef struct Hub {
	struct Hub *forw;
	struct Hub *unused_04;    /* unused, but part of the layout */
	int id;    /* unused, but part of the layout */
	Pipe *control, *interrupt;
	Request command, poll;
	int power, self_powered;    /* unused, but part of the layout */
	HubDescriptor desc;
	int ports, port, resetting;
	struct {
		u_short status, changes;
	} hub_status;
	u_int port_status;
	u_char bitmap[32];
} Hub;

static Hub *free_hubs = NULL;
static int next_id = 0;
static void scan_change_bitmap(Request *req);

static Hub *alloc_hub(void)
{
	Hub *hub = free_hubs;

	if (hub) {
		free_hubs = hub->forw;
		hub->desc.type = 0;
		hub->poll.busy = 0;
		hub->command.busy = 0;
		hub->id = next_id++;
	}
	return hub;
}

static void free_hub(Hub *hub)
{
	hub->forw = free_hubs;
	free_hubs = hub;
}

static Device *port_device(Device *parent, int port)
{
	Device *child;

	child = parent->children;
	goto check;
next:
	child = child->forw;
check:
	if (child && --port > 0)
		goto next;
	return child;
}

static void poll_hub(Hub *hub)
{
	Pipe *pipe = hub->interrupt;

	if (!hub->poll.busy) /* NOTE: bug: the hub's own bit is omitted when rounding up the port count. */
		submit_request(pipe, &hub->poll, hub->bitmap, (hub->ports + 7) >> 3, scan_change_bitmap);
}

static void hub_control_transfer(Hub *hub, u_char type, u_char request, u_short value, u_short index, u_short length,
    void *buf, Completion done, char *caller)
{
	if (hub->command.busy)
		printf("hub_control_transfer: busy - %s\n", caller);
	else
		control_request(hub->control, &hub->command, type, request, value, index, length, buf, done);
}

static void reset_child(void *arg)
{
	reset_device(arg);
}

static void clear_port_feature(Request *req)
{
	Hub *hub = req->arg;
	Device *parent = hub->control->device;
	u_int status = hub->port_status;
	Device *child;
	int feature = -1;

	if (req->result)
		return;
	if (status & (1 << C_PORT_CONNECTION))
		feature = C_PORT_CONNECTION;
	else if (status & (1 << C_PORT_ENABLE))
		feature = C_PORT_ENABLE;
	else if (status & (1 << C_PORT_SUSPEND))
		feature = C_PORT_SUSPEND;
	else if (status & (1 << C_PORT_OVER_CURRENT))
		feature = C_PORT_OVER_CURRENT;
	else if (status & (1 << C_PORT_RESET))
		feature = C_PORT_RESET;
	if (feature >= 0) {
		hub->port_status &= ~(1 << feature);
		hub_control_transfer(hub, PORT_OUT, USB_REQ_CLEAR_FEATURE, feature, hub->port, 0, NULL,
		    clear_port_feature, "clear_port_feature");
		return;
	}
	child = port_device(parent, hub->port);
	if (child) {
		if (!(status & (1 << PORT_CONNECTION))) {
			disconnect_device(child);
		} else {
			switch (child->state) {
			case DEVICE_IDLE:
				child->state = DEVICE_DEBOUNCE;
				start_timer(&child->timer, reset_child, child, CONNECT_DELAY);
				return;
			case DEVICE_RESETTING:
				if (status & (1 << PORT_ENABLE)) {
					child->state = DEVICE_ADDRESSING;
					child->low_speed = (status & (1 << PORT_LOW_SPEED)) != 0;
					if (add_endpoint(child, NULL, 0))
						set_address(child);
					hub->resetting = 0;
				}
				break;
			}
		}
	}
	scan_change_bitmap(&hub->poll);
}

static void reset_done_poll(Request *req)
{
	Hub *hub = req->arg;

	if (!req->result)
		poll_hub(hub);
}

void hub_port_reset(Device *dev)
{
	Hub *hub = dev->parent->priv;

	hub->resetting = dev->port;
	hub_control_transfer(hub, PORT_OUT, USB_REQ_SET_FEATURE, PORT_RESET, dev->port, 0, NULL, reset_done_poll,
	    "hub_port_reset");
}

static void clear_hub_feature(Request *req)
{
	Hub *hub = req->arg;

	if (req->result)
		return;
	if (hub->hub_status.changes & (1 << C_HUB_LOCAL_POWER)) {
		hub->hub_status.changes &= ~(1 << C_HUB_LOCAL_POWER);
		hub_control_transfer(hub, HUB_OUT, USB_REQ_CLEAR_FEATURE, C_HUB_LOCAL_POWER, 0, 0, NULL,
		    clear_hub_feature, "clear_hub_feature");
	} else if (hub->hub_status.changes & (1 << C_HUB_OVER_CURRENT)) {
		hub->hub_status.changes &= ~(1 << C_HUB_OVER_CURRENT);
		hub_control_transfer(hub, HUB_OUT, USB_REQ_CLEAR_FEATURE, C_HUB_OVER_CURRENT, 0, 0, NULL,
		    clear_hub_feature, "clear_hub_feature");
	} else {
		scan_change_bitmap(&hub->poll);
	}
}

static inline int port_changed(Hub *hub, int port)
{
	return (hub->bitmap[port >> 3] >> (port & 7)) & 1;
}

static void scan_change_bitmap(Request *req)
{
	Hub *hub = req->arg;
	int port;

	if (req->result)
		return;
	if (hub->bitmap[0] & 1) {
		hub->bitmap[0] &= ~1;
		hub_control_transfer(hub, HUB_IN, USB_REQ_GET_STATUS, 0, 0, sizeof(hub->hub_status), &hub->hub_status,
		    clear_hub_feature, "scan_change_bitmap");
		return;
	}
	/* During reset only the port being reset can advance the state machine. */
	port = hub->resetting;
	if (port > 0) {
		if (port_changed(hub, port))
			goto changed;
		goto poll;
	}
	for (port = 1; port <= hub->ports; port++) {
		if (!port_changed(hub, port))
			continue;
changed:
		hub->bitmap[port >> 3] &= ~(1 << (port & 7));
		hub->port = port;
		hub_control_transfer(hub, PORT_IN, USB_REQ_GET_STATUS, 0, hub->port, sizeof(hub->port_status),
		    &hub->port_status, clear_port_feature, "scan_change_bitmap");
		return;
	}
poll:
	poll_hub(hub);
}

static void set_port_power(Request *req)
{
	Hub *hub = req->arg;

	if (hub->port > 0 && req->result)
		return;
	if (++hub->port <= hub->ports)
		hub_control_transfer(hub, PORT_OUT, USB_REQ_SET_FEATURE, PORT_POWER, hub->port, 0, NULL, set_port_power,
		    "set_port_power");
	else
		poll_hub(hub);
}

static void hub_status_done(Request *req)
{
	Hub *hub = req->arg;
	Device *dev = hub->control->device;
	int i;

	if (req->result)
		return;
	hub->ports = hub->desc.ports;
	hub->port = hub->resetting = 0;
	for (i = 0; i < hub->ports; i++) {
		if (i >= config.ports)
			break;
		if (!alloc_device(dev, i + 1)) {
			hub->ports = i;
			break;
		}
	}
	if (hub->ports > 0)
		set_port_power(req);
}

static void get_hub_status(Request *req)
{
	Hub *hub = req->arg;

	hub_control_transfer(hub, HUB_IN, USB_REQ_GET_STATUS, 0, 0, sizeof(hub->hub_status), &hub->hub_status,
	    hub_status_done, "get_hub_status");
}

static void hub_descriptor_done(Request *req)
{
	Hub *hub = req->arg;
	HubDescriptor *desc = &hub->desc;

	if (!req->result && desc->ports <= config.ports)
		get_hub_status(req);
}

static void set_configuration_done(Request *req)
{
	Hub *hub = req->arg;
	HubDescriptor *desc = &hub->desc;

	if (req->result)
		return;
	if (desc->type != USB_DT_HUB)
		hub_control_transfer(hub, HUB_IN, USB_REQ_GET_DESCRIPTOR, USB_DT_HUB << 8, 0, sizeof(*desc), desc,
		    hub_descriptor_done, "set_configuration_done");
	else if (desc->ports <= config.ports)
		get_hub_status(req);
}

static int hub_attach(int id)
{
	Device *dev;
	UsbConfigDescriptor *cfg;
	UsbInterfaceDescriptor *intf;
	UsbEndpointDescriptor *ep;
	HubDescriptor *desc;
	Hub *hub;
	Pipe *pipe;

	dev = get_device(id);
	if (!dev)
		return -1;
	cfg = scan_descriptor(id, NULL, USB_DT_CONFIG);
	if (!cfg || cfg->bNumInterfaces != 1)
		return -1;
	intf = scan_descriptor(id, cfg, USB_DT_INTERFACE);
	if (!intf)
		return -1;
	if (intf->bNumEndpoints != 1)
		return -1;
	ep = scan_descriptor(id, intf, USB_DT_ENDPOINT);
	if (!ep || !(ep->bEndpointAddress & USB_ENDPOINT_DIR_MASK)
	    || (ep->bmAttributes & USB_ENDPOINT_XFERTYPE_MASK) != USB_ENDPOINT_XFER_INT)
		return -1;
	if ((config.ports + 8) / 8 < USB_MAX_PACKET_SIZE(ep))
		return -1;
	desc = scan_descriptor(id, ep, USB_DT_HUB);
	hub = alloc_hub();
	if (!hub)
		return -1;
	dev->priv = hub;
	hub->control = dev->pipes;
	pipe = open_pipe(dev, ep, 0);
	if (!pipe) {
		free_hub(hub);
		return -1;
	}
	hub->interrupt = pipe;
	hub->poll.arg = hub;
	hub->command.arg = hub;
	hub->power = cfg->MaxPower;
	hub->self_powered = (cfg->bmAttributes >> 6) & 1;
	if (desc) {
		int length = desc->length;
		int size = sizeof(*desc);

		if (length < size)
			size = length;
		bcopy(desc, &hub->desc, size);
	}
	hub_control_transfer(hub, USB_DIR_OUT, USB_REQ_SET_CONFIGURATION, cfg->bConfigurationValue, 0, 0, NULL,
	    set_configuration_done, "hub_attach");
	return 0;
}

static int hub_detach(int id)
{
	Device *dev = get_device(id);

	if (!dev)
		return -1;
	free_hub(dev->priv);
	return 0;
}

static int hub_probe(int id)
{
	UsbDeviceDescriptor *desc = scan_descriptor(id, NULL, USB_DT_DEVICE);

	if (desc && desc->bDeviceClass == USB_CLASS_HUB)
		return desc->bNumConfigurations == 1;
	return 0;
}

static sceUsbdLddOps hub_driver = { NULL, NULL, "hub", hub_probe, hub_attach, hub_detach, { 0 }, NULL };

int init_hubs(void)
{
	int size = config.hubs * sizeof(Hub);
	Hub *hub;
	int i;
	void *gp;

	free_hubs = hub = usb_alloc(size);
	if (!hub)
		return -1;
	bzero(hub, size);
	config.allocated += size;
	for (i = 0; i < config.hubs; i++, hub++)
		hub->forw = i < config.hubs - 1 ? hub + 1 : NULL;
	gp = (void *)GetGP();
	register_ldd(&hub_driver, gp);
	return 0;
}
