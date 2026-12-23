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
#define DEV9_LOG_STAMP  16      /* room for the time in front of a line */

static struct ioplog dev9_log;
static int dev9_log_newline = 1;
static int dev9_log_full;
static char dev9_log_last[DEV9_LOG_LINE];  /* the last whole line, without its time */
static int dev9_log_repeats;               /* of that line, not written yet */

/* Adds len bytes to the log, or counts them as lost; with interrupts off. */
static void dev9_log_add(const char *s, int len)
{
	int i;

	if (dev9_log_full || dev9_log.len + len > IOPLOG_SIZE) {
		dev9_log_full = 1;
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
	char buf[DEV9_LOG_STAMP + DEV9_LOG_LINE];
	char note[DEV9_LOG_STAMP * 3];
	SysClock clock;
	u_int sec, usec;
	va_list ap;
	char *stamp, *msg;
	int len, slen, oldstat, whole, i;

	msg = buf + DEV9_LOG_STAMP;
	va_start(ap, fmt);
	len = vsprintf(msg, fmt, ap);
	va_end(ap);
	printf("%s", msg);
	if (len <= 0) {
		return len;
	}
	GetSystemTime(&clock);
	SysClock2USec(&clock, &sec, &usec);
	slen = sprintf(note, "%d.%02d ", sec, usec / 10000);
	stamp = msg - slen;
	for (i = 0; i < slen; i++) {
		stamp[i] = note[i];
	}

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
			dev9_log_add(stamp, slen + len);
		} else {
			dev9_log_add(msg, len);
		}
		strcpy(dev9_log_last, whole ? msg : "");
	}
	dev9_log_newline = msg[len - 1] == '\n';
	CpuResumeIntr(oldstat);
	return len;
}
#endif
