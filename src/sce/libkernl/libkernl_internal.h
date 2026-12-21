/* libkernl: what its objects share. */

#ifndef LIBKERNL_INTERNAL_H
#define LIBKERNL_INTERNAL_H

#include <eetypes.h>

#define READ_STATUS(var) __asm__ volatile("mfc0 %0, $12" : "=r"(var))
#define UNCACHED(p) ((void *)((u_int)(p) | 0x20000000))

/* The four ASCII digits after "PsIIlibkernl" in klib.s. */
extern char __ps2_klibinfo__[16];
#define KLIB_VERSION (&__ps2_klibinfo__[12])
#define KLIB_VERSION_LEN 4

#define SIF_RETRY_DELAY 0x100000

/* SIF_CMDC_INIT_CMD options */
#define SIF_INIT_CMD 0
#define SIF_INIT_RPC 1

/* InitAlarm and the kernel code it installs use the same dispatch slots. */
#define EENULL_ADDR 0x82000  /* user-mode entry for alarm handlers */
#define ALARM_RETURN 0x08
#define ALARM_SET 0xfc
#define ALARM_RELEASE 0xfd
#define ALARM_ISET 0xfe
#define ALARM_IRELEASE 0xff
#define ALARM_INTERRUPT 0x12c  /* timer 3 */

struct syscall_ent {
	int num;
	void *func;
};

void InitAlarm(void);

int sceTtyInit(void);
int sceTtyWrite(const char *buf, int size);
int sceTtyRead(char *buf, int size);
void sceResetttyinit(void);

#endif /* LIBKERNL_INTERNAL_H */
