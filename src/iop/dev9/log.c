/*
 * The log of a debug build: the messages of DEV9, ATAD and HDD, each line
 * after the time since the IOP started, kept for osdboot to show
 * (include/common/ioplog.h) and printed as before. A line that repeats the
 * one before is counted instead; once the log is full, the rest is counted
 * as lost.
 */

#include "debug_build.h"

#if OSDBOOT_DEBUG
#include <kernel.h>
#include <stdarg.h>
#include <stdio.h>
#include <sysclib.h>
#include <ioplog.h>
#include "dev9priv.h"

#undef printf

#define DEV9_LOG_LINE   256
#define DEV9_LOG_STAMP  16      /* room for the time of a line */

static struct ioplog dev9_log;
static int dev9_log_newline = 1;
static char dev9_log_last[DEV9_LOG_LINE];  /* the last whole line, without its time */
static int dev9_log_repeats;               /* of that line, not written yet */

/* Adds len bytes to the log, or counts them as lost; with interrupts off. */
static void dev9_log_add(const char *s, int len)
{
	int i;

	if (dev9_log.lost != 0 || dev9_log.len + len > IOPLOG_SIZE) {
		dev9_log.lost += len;
		return;
	}
	for (i = 0; i < len; i++) {
		dev9_log.text[dev9_log.len + i] = s[i];
	}
	dev9_log.len += len;
}

int Dev9Log(const char *fmt, ...)
{
	char msg[DEV9_LOG_LINE];
	char stamp[DEV9_LOG_STAMP];
	char note[DEV9_LOG_STAMP * 3];
	SysClock clock;
	u_int sec, usec;
	va_list ap;
	int len, oldstat, whole;

	va_start(ap, fmt);
	len = vsprintf(msg, fmt, ap);
	va_end(ap);
	printf("%s", msg);
	if (len <= 0) {
		return len;
	}
	GetSystemTime(&clock);
	SysClock2USec(&clock, &sec, &usec);
	sprintf(stamp, "%d.%02d ", sec, usec / 10000);

	CpuSuspendIntr(&oldstat);
	if (dev9_log.magic[0] != IOPLOG_MAGIC0) {
		dev9_log.magic[0] = IOPLOG_MAGIC0;
		dev9_log.magic[1] = IOPLOG_MAGIC1;
	}
	whole = dev9_log_newline && msg[len - 1] == '\n';
	if (whole && strcmp(msg, dev9_log_last) == 0) {
		dev9_log_repeats++;
	} else {
		if (dev9_log_repeats != 0) {
			sprintf(note, "  the line above %d more times\n", dev9_log_repeats);
			dev9_log_add(note, strlen(note));
			dev9_log_repeats = 0;
		}
		if (dev9_log_newline) {
			dev9_log_add(stamp, strlen(stamp));
		}
		dev9_log_add(msg, len);
		strcpy(dev9_log_last, whole ? msg : "");
	}
	dev9_log_newline = msg[len - 1] == '\n';
	CpuResumeIntr(oldstat);
	return len;
}
#endif
