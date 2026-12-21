/* libkernl 2340: INTC and DMAC mask calls and the alarm patch.
 * Thread callers save and restore the interrupt enable bit. The i-prefixed
 * calls run with interrupts already disabled. */

#include <stddef.h>
#include <eekernel.h>
#include <eeregs.h>
#include "libkernl_internal.h"

#define ALARM_PATCH_ADDR    0x80076000  /* the fixed alarm calls, in kernel memory */

int DisableIntc(int cause)
{
	int eie;
	int ret;

	READ_STATUS(eie);
	eie &= STATUS_EIE;
	if (eie) {
		DI();
	}
	ret = _DisableIntc(cause);
	__asm__ volatile("sync");
	if (eie) {
		EI();
	}
	return ret;
}

int EnableIntc(int cause)
{
	int eie;
	int ret;

	READ_STATUS(eie);
	eie &= STATUS_EIE;
	if (eie) {
		DI();
	}
	ret = _EnableIntc(cause);
	__asm__ volatile("sync");
	if (eie) {
		EI();
	}
	return ret;
}

int DisableDmac(int ch)
{
	int eie;
	int ret;

	READ_STATUS(eie);
	eie &= STATUS_EIE;
	if (eie) {
		DI();
	}
	ret = _DisableDmac(ch);
	__asm__ volatile("sync");
	if (eie) {
		EI();
	}
	return ret;
}

int EnableDmac(int ch)
{
	int eie;
	int ret;

	READ_STATUS(eie);
	eie &= STATUS_EIE;
	if (eie) {
		DI();
	}
	ret = _EnableDmac(ch);
	__asm__ volatile("sync");
	if (eie) {
		EI();
	}
	return ret;
}

int iEnableIntc(int cause)
{
	int ret;

	ret = _iEnableIntc(cause);
	__asm__ volatile("sync");
	return ret;
}

int iDisableIntc(int cause)
{
	int ret;

	ret = _iDisableIntc(cause);
	__asm__ volatile("sync");
	return ret;
}

int iEnableDmac(int ch)
{
	int ret;

	ret = _iEnableDmac(ch);
	__asm__ volatile("sync");
	return ret;
}

int iDisableDmac(int ch)
{
	int ret;

	ret = _iDisableDmac(ch);
	__asm__ volatile("sync");
	return ret;
}

#define ALARM_COPY      0x5a   /* RFU090 */
#define ALARM_LOOKUP    0x5b   /* RFU091 */
#define ALARM_SETUP     0x74   /* RFU116 */

#define SYSCALL(num) __asm__ volatile("addiu $3, $0, %0; syscall" : : "i"(num))

static int kCopy(u_int *dst, u_int *src, u_int size);

/* The patch image includes the alarm code and its initialized data. */
extern u_int srcfile[], srcfile_end[];

/* Calls the user handler with a stack starting 64 bytes below EENULL_ADDR,
 * then returns to the kernel through syscall -8. */
static u_int eenull[0x28 / 4] = {
	0x3c1d0008,
	0x0060f809,
	0x27bd1fc0,
	0x2403fff8,
	0x0000000c,
};

/* The copy routine, the call that returns the patched entries, and the
 * calls replaced through it. */
static struct syscall_ent SysEntry[] = {
	{ ALARM_COPY, kCopy },
	{ ALARM_LOOKUP, (void *)ALARM_PATCH_ADDR },
	{ ALARM_SET, NULL },
	{ ALARM_ISET, NULL },
	{ ALARM_RELEASE, NULL },
	{ ALARM_IRELEASE, NULL },
	{ ALARM_INTERRUPT, NULL },
	{ ALARM_RETURN, NULL },
};

static void setup(int num, void *func);
static void Copy(void *dst, void *src, int size);
static void *GetEntryAddress(int num);

/* Installs a handler in the kernel dispatch table. */
static void setup(int num, void *func)
{
	SYSCALL(ALARM_SETUP);
}

/* Runs kCopy in kernel mode. */
static void Copy(void *dst, void *src, int size)
{
	SYSCALL(ALARM_COPY);
}

/* Copies whole words into kernel memory. */
static int kCopy(u_int *dst, u_int *src, u_int size)
{
	u_int i;

	size >>= 2;
	for (i = 0; i < size; i++) {
		*dst++ = *src++;
	}
	return 0;
}

/* Looks up a replacement in the copy of the patch in kernel memory. */
static void *GetEntryAddress(int num)
{
	SYSCALL(ALARM_LOOKUP);
}

void InitAlarm(void)
{
	u_int i;

	/* Treat an enabled timer 3 compare interrupt as a sign of an earlier patch. */
	if (*T3_MODE & T_MODE_CMPE_M) {
		return;
	}
	setup(SysEntry[0].num, SysEntry[0].func);
	Copy((void *)ALARM_PATCH_ADDR, srcfile, (char *)srcfile_end - (char *)srcfile);
	Copy((void *)EENULL_ADDR, eenull, sizeof(eenull));
	FlushCache(WRITEBACK_DCACHE);
	FlushCache(INVALIDATE_ICACHE);
	setup(SysEntry[1].num, SysEntry[1].func);
	for (i = 2; i < sizeof(SysEntry) / sizeof(SysEntry[0]); i++) {
		setup(SysEntry[i].num, GetEntryAddress(SysEntry[i].num));
	}
}
