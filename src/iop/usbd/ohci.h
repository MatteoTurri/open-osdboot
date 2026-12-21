/* OHCI registers, endpoint descriptors and transfer descriptors. */

#ifndef USBD_OHCI_H
#define USBD_OHCI_H

#include "internal.h"

#define OHCI_BASE       ((volatile OhciRegs *)0xbf801600)
#define OHCI_PORTS      2
#define OHCI_ED_COUNT   (PIPE_ISOC + 1)

/* HcCommandStatus */
#define OHCI_HCR        1
#define OHCI_CLF        2
#define OHCI_BLF        4

/* HcInterruptStatus, HcInterruptEnable, HcInterruptDisable */
#define OHCI_SO         0x01
#define OHCI_WDH        0x02
#define OHCI_SF         0x04
#define OHCI_RD         0x08
#define OHCI_UE         0x10
#define OHCI_FNO        0x20
#define OHCI_RHSC       0x40
#define OHCI_OC         0x40000000
#define OHCI_MIE        0x80000000

/* endpoint descriptor: flags, and the low bits of head */
#define ED_OUT          0x0800
#define ED_IN           0x1000
#define ED_LOW_SPEED    0x2000
#define ED_SKIP         0x4000
#define ED_ISOC         0x8000
#define ED_HALTED       1
#define ED_CARRY        2

/* transfer descriptors */
#define OHCI_OFFSET       0xfff
#define TD_ROUND          (1 << 18)
#define TD_OUT            (1 << 19)
#define TD_IN             (2 << 19)
#define TD_DIRECTION      (3 << 19)
#define TD_NO_INTERRUPT   (7 << 21)
#define TD_DATA0          (2 << 24)
#define TD_DATA1          (3 << 24)
#define TD_NOT_ACCESSED   (14U << 28)
#define ITD_NOT_ACCESSED  (14 << 12)

#define WAIT_GTD          1
#define WAIT_ITD          2

#define UNQUEUE(pipe) { \
    if ((pipe)->queued) { \
        UNLINK(hc->pending, hc->last_pending, pipe, pending_next, pending_prev); \
        (pipe)->queued = 0; \
    } \
}
#define ENQUEUE(pipe, kind) { \
    if (!(pipe)->queued) { \
        if (((pipe)->pending_prev = hc->last_pending) != NULL) \
            (pipe)->pending_prev->pending_next = (pipe); \
        else \
            hc->pending = (pipe); \
        (pipe)->pending_next = NULL; \
        hc->last_pending = (pipe); \
        (pipe)->queued = (kind); \
    } \
}

#define ED_NUMBER(n)    (((n) & 0x1f) << 7)
#define ED_ADDR_MASK    0x7f
#define ED_MAX_PACKET_MASK 0x07ff0000
#define ED_MAX_PACKET(n) (((u_int)(n) << 16) & ED_MAX_PACKET_MASK)
#define ED_PACKET_SIZE(ed) (((ed)->flags & ED_MAX_PACKET_MASK) >> 16)
#define ED_POINTER(n)   ((n) & ~15)

typedef struct Gtd {
	u_int flags, current;
	struct Gtd *next;
	u_int end;
} Gtd;

typedef struct Itd {
	u_int flags, page;
	struct Itd *next;
	u_int end;
	u_short packets[8];
} Itd;

typedef struct {
	Endpoint *interrupt[OHCI_PERIOD];
	u_short frame, pad;
	u_int done;
	u_char reserved[120];
} Hcca;

typedef struct {
	u_int revision, control, command, status, enable, disable;
	Hcca *hcca;
	Endpoint *periodic_current, *control_head, *control_current, *bulk_head, *bulk_current;
	u_int done, interval, remaining, frame, periodic_start, low_speed_threshold;
	u_int hub_a, hub_b, hub_status, ports[OHCI_PORTS];
} OhciRegs;

typedef struct {
	volatile OhciRegs *regs;
	volatile Hcca *hcca;
	Endpoint *schedule;
	Gtd *free_gtd, *gtds, *gtd_end;
	Itd *free_itd, *itds, *itd_end;
	Request **gtd_owner, **itd_owner, *requests, *free_requests, *last_request;
	Device *devices, *free_devices, *last_device;
	Pipe *pipes, *free_pipes, *last_pipe, *pending, *last_pending;
	int resetting;
	int interrupts, overruns, writebacks, frames, resumes, errors, overflows, changes, ownership;
	Timer *timers, *last_timer;
	Device *root;
} Controller;

extern Controller *hc;
Pipe *alloc_pipe(Device *dev, int aligned);
int schedule_control(Pipe *pipe);
int schedule_data(Pipe *pipe);
int schedule_isochronous(Pipe *pipe);
Pipe *free_pipe(Device *dev, Pipe *pipe);
Gtd *alloc_gtd(void);
void free_gtd(Gtd *td);
Itd *alloc_itd(void);
void free_itd(Itd *td);
void run_timers(void);
void link_endpoint(int index, Endpoint *ed);
void unlink_endpoint(int index, Endpoint *ed);
void hub_port_reset(Device *dev);

#endif
