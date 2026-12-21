/* USBD device enumeration, transfer queues and host controller interface. */

#ifndef USBD_INTERNAL_H
#define USBD_INTERNAL_H

#include <usbd.h>
#include <kernel.h>
#include <sysclib.h>
#include <iopregs.h>

#define RestoreGP() __asm__ volatile ("la $gp, _gp")

#define APPEND(head, tail, item) { \
    if (((item)->back = (tail)) != NULL) \
        (item)->back->forw = (item); \
    else \
        (head) = (item); \
    (item)->forw = NULL; \
    (tail) = (item); \
}

#define REMOVE(head, tail, item) UNLINK(head, tail, item, forw, back)
#define REPLACE_LINK(end, item, link, other) { \
    __typeof__(item) neighbor = (item)->other; \
    if ((item)->link) \
        (item)->link->other = neighbor; \
    else \
        (end) = neighbor; \
}
#define UNLINK(head, tail, item, forw, back) { \
    REPLACE_LINK(tail, item, forw, back); \
    REPLACE_LINK(head, item, back, forw); \
}

/*
 * Hub port features. The port status of the root hub and of an external hub
 * holds feature n in bit n and its change in bit n + 16.
 */
#define PORT_CONNECTION     0
#define PORT_ENABLE         1
#define PORT_SUSPEND        2
#define PORT_OVER_CURRENT   3
#define PORT_RESET          4
#define PORT_POWER          8
#define PORT_LOW_SPEED      9
#define C_PORT_CONNECTION   16
#define C_PORT_ENABLE       17
#define C_PORT_SUSPEND      18
#define C_PORT_OVER_CURRENT 19
#define C_PORT_RESET        20
#define CONNECT_DELAY       501

/* Pipe.schedule: 0 to 62 the nodes of the interrupt tree, then the lists */
#define OHCI_PERIOD  32
#define PIPE_CONTROL (2 * OHCI_PERIOD - 1)
#define PIPE_BULK    (PIPE_CONTROL + 1)
#define PIPE_ISOC    (PIPE_BULK + 1)

/* Device.state */
#define DEVICE_IDLE         1
#define DEVICE_DEBOUNCE     3
#define DEVICE_WAIT_RESET   4
#define DEVICE_RESETTING    5
#define DEVICE_ADDRESSING   6
#define DEVICE_ADDRESSED   7
#define DEVICE_READY        8

#define USB_EVENT 1

typedef struct Device Device;
typedef struct Pipe Pipe;
typedef struct Request Request;
typedef struct Report Report;
typedef void (*Completion)(Request *);

struct Report {
	Report *forw, *back;
	int configuration, interface, length;
	u_char data[0];
};

struct Request {
	int id;    /* unused, but part of the layout */
	int busy;
	Request *forw, *back;
	Pipe *pipe;
	UsbDeviceRequest setup;
	void *buffer;
	int length;
	Completion complete;
	int result, count;
	void *option, *arg;
	sceUsbdDoneCallback callback;
	void *gp;
};

typedef struct Timer {
	int active;
	struct Timer *forw, *back;
	void (*callback)(void *);
	void *arg;
	int delay;
} Timer;

struct Device {
	int id;
	Device *forw, *back;
	Pipe *pipes, *last_pipe;
	sceUsbdLddOps *driver;
	u_char state, address, low_speed, resetting;
	Device *children, *last_child, *parent;
	int port;
	void *priv;
	Timer timer;
	Request request;
	int retry_delay;
	u_char *descriptors, *end;
	int config_step;
	int string_count;    /* unused, but part of the layout */
	u_char strings[32];
	u_char unused_bc[260]; /* unused, but part of the layout */
	Report *current_report, *reports, *last_report;
};

typedef struct Endpoint {
	u_int flags, tail, head;
	struct Endpoint *next;
} Endpoint;

struct Pipe {
	int id;
	int queued;
	Pipe *forw, *back;
	Pipe *pending_next, *pending_prev;
	Device *device;
	Request *requests, *last_request;
	Endpoint *ed;
	int schedule;
	int frame;
	Timer timer;
	int aligned;
};

typedef struct {
	int devices, endpoints, gtds, itds, requests, config_size, hubs, ports;
	int allocated, intr_priority, callback_priority, reports;
	void *controller;    /* unused, but part of the layout */
} Config;

typedef struct {
	int lock, intr_thread, intr_event, callback_thread, callback_event;
} Driver;

typedef struct {
	Request *head, *tail;
} RequestQueue;

extern Config config;
extern Driver driver;
extern RequestQueue completed;

void *usb_alloc(int size);
int usb_free(void *ptr);
int usb_init(void);
int handle_interrupt(void);
void enable_interrupts(void);
int start_timer(Timer *timer, void (*callback)(void *), void *arg, int delay);
int cancel_timer(Timer *timer);
int reset_device(Device *dev);
int reset_done(Device *dev);
int free_device(Device *dev);
int init_controller(void);
int init_hubs(void);
int set_address(Device *dev);
int disconnect_device(Device *dev);
int call_driver(int (*callback)(int), int id, void *gp);
int scan_reports(Device *dev, u_char *p, u_char *end);
extern char *usb_version;

Device *alloc_device(Device *parent, int port);
Device *get_device(int id);
Pipe *get_pipe(int id);
Device *root_device(void);
Request *alloc_request(void);
int free_request(Request *req);
Pipe *add_endpoint(Device *dev, UsbEndpointDescriptor *desc, int aligned);
int remove_endpoint(Device *dev, Pipe *pipe);
int schedule_pipe(Pipe *pipe);
int usb_lock(void);
int usb_unlock(void);
int register_ldd(sceUsbdLddOps *ldd, void *gp);
int register_autoloader(sceUsbdLddOps *ldd, void *gp);
int unregister_ldd(sceUsbdLddOps *ldd);
int unregister_autoloader(void);
void *scan_descriptor(int id, void *ptr, u_char type);
int device_location(Device *dev, u_char *path);
Pipe *open_pipe(Device *dev, UsbEndpointDescriptor *desc, int aligned);
int close_pipe(Pipe *pipe);
int submit_request(Pipe *pipe, Request *req, void *buf, int len, Completion done);
int control_request(Pipe *pipe, Request *req, u_char type, u_char request, u_short value, u_short index, u_short length,
    void *buf, Completion done);
void attach_device(Device *dev);
void read_report(Request *req);
#endif
