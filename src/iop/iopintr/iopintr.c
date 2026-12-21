/*
 * IOP interrupt relay: passes the interrupts of the DEV9 expansion device and
 * of USB on to the Linux kernel on the EE, as SBUS interrupts.
 */

#include <kernel.h>
#include <stdio.h>
#include <iopregs.h>

ModuleInfo Module = { "iopintr", 0x0101 };

/* SIF_SMFLG: the IOP writes a bit to set it and the EE writes it to clear it */
#define SMFLG_PCIC          0x100   /* the kernel's IRQ_SBUS_PCIC */
#define SMFLG_USB           0x400   /* IRQ_SBUS_USB */

#define IDLE_THREAD_PRIO    LOWEST_PRIORITY
#define IDLE_THREAD_STACK   0x200

/* Pulses the EE interrupt line and reads back the control register to flush the writes. */
static inline int relay_intr(u_int source)
{
	volatile u_int dummy;

	*IOP_SIF_SMFLG = source;
	*IOP_SBUS_CTRL |= SBUS_CTRL_EE_INTR;
	*IOP_SBUS_CTRL &= ~SBUS_CTRL_EE_INTR;
	dummy = *IOP_SBUS_CTRL;
	return 1;
}

static int usb_intr(void *arg)
{
	return relay_intr(SMFLG_USB);
}

static int dev9_intr(void *arg)
{
	return relay_intr(SMFLG_PCIC);
}

static void idle_thread(void)
{
	for (;;) {
		SleepThread();
	}
}

int start(int argc, char *argv[])
{
	struct ThreadParam param;
	int ret;
	int thid;

	ret = RegisterIntrHandler(INUM_PCMCIA, HTYPE_C, dev9_intr, NULL);
	if (ret != 0) {
		printf("error %d\n", ret);
		return -1; /* NOTE: bug: LOADCORE takes -1 as a reboot handler at 0xfffffffc */
	}
	ret = RegisterIntrHandler(INUM_USB, HTYPE_C, usb_intr, NULL);
	if (ret != 0) {
		printf("error %d\n", ret);
		return -1; /* NOTE: bug: leaves DEV9 registered and gives LOADCORE the same invalid handler */
	}
	CpuEnableIntr();
	EnableIntr(INUM_PCMCIA);
	EnableIntr(INUM_USB);

	param.attr = TH_C;
	param.entry = idle_thread;
	param.initPriority = IDLE_THREAD_PRIO;
	param.stackSize = IDLE_THREAD_STACK;
	param.option = 0;
	thid = CreateThread(&param);
	if (thid <= 0) {
		printf("cannot create thread\n");
		return -1; /* NOTE: bug: leaves both interrupts enabled and gives LOADCORE the same invalid handler */
	}
	StartThread(thid, 0);
	return RESIDENT_END;
}
