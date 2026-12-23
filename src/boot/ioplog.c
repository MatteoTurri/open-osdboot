/*
 * The log of the IOP drivers in a debug build (include/common/ioplog.h): found
 * in IOP memory, which the EE reads uncached in kernel mode, and added to the
 * debug log a line at a time.
 */

#include <stddef.h>
#include "dbg.h"

#if OSDBOOT_DEBUG
#include <ioplog.h>
#include "cpu.h"

#define IOP_MEM             0xbc000000  /* IOP memory, uncached */
#define IOP_MEM_SIZE        0x200000
#define IOPLOG_SCAN_STEP    0x10000     /* the bytes read with interrupts off */
#define IOPLOG_LINE         200         /* the rest of a longer line is left out */

static volatile struct ioplog *ioplog;  /* found by ioplog_scan */
static unsigned int ioplog_shown;       /* the bytes of text already shown */
static unsigned int ioplog_lost;        /* the bytes lost, as last reported */
static char ioplog_text[IOPLOG_SIZE] __attribute__((aligned(4)));

/* Returns the first log in IOP memory from offset on, or NULL. */
static volatile struct ioplog *ioplog_scan(unsigned int offset)
{
	volatile unsigned int *p, *end;
	unsigned int sr, next;

	sr = cpu_get_status();
	for (offset &= ~3; offset < IOP_MEM_SIZE; offset = next) {
		next = (offset + IOPLOG_SCAN_STEP) & ~(IOPLOG_SCAN_STEP - 1);
		cpu_set_status(sr & ~SR_KERNEL_DI);
		p = (volatile unsigned int *)(IOP_MEM + offset);
		end = (volatile unsigned int *)(IOP_MEM + next);
		for (; p < end; p++) {
			if (p[0] == IOPLOG_MAGIC0 && (unsigned int)(p + 1) < IOP_MEM + IOP_MEM_SIZE
			    && p[1] == IOPLOG_MAGIC1) {
				cpu_set_status(sr);
				return (volatile struct ioplog *)p;
			}
		}
		cpu_set_status(sr);
	}
	return NULL;
}

/* Clears the magic of each log a run before left in IOP memory: called
   before the IOP is reset, so that only the log of this run is found. */
void ioplog_clear(void)
{
	volatile struct ioplog *log;
	unsigned int sr, offset;
	int n;

	n = 0;
	offset = 0;
	while ((log = ioplog_scan(offset)) != NULL) {
		sr = cpu_get_status();
		cpu_set_status(sr & ~SR_KERNEL_DI);
		log->magic[0] = 0;
		cpu_set_status(sr);
		offset = (unsigned int)log - IOP_MEM + 4;
		n++;
	}
	ioplog = NULL;
	ioplog_shown = 0;
	ioplog_lost = 0;
	if (n != 0) {
		dbg_printf("ioplog: %d old log%s cleared\n", n, n > 1 ? "s" : "");
	}
}

/* Adds the lines of the IOP log written since the last call to the debug log. */
void ioplog_show(void)
{
	char line[IOPLOG_LINE + 1];
	unsigned int sr, len, lost, i;
	int n;

	if (ioplog == NULL && (ioplog = ioplog_scan(0)) == NULL) {
		dbg_printf("ioplog: no IOP log\n");
		return;
	}
	sr = cpu_get_status();
	cpu_set_status(sr & ~SR_KERNEL_DI);
	if (ioplog->magic[0] != IOPLOG_MAGIC0 || ioplog->magic[1] != IOPLOG_MAGIC1) {
		cpu_set_status(sr);
		dbg_printf("ioplog: the IOP log is gone\n");
		ioplog = NULL;
		return;
	}
	len = ioplog->len;
	lost = ioplog->lost;
	if (len > IOPLOG_SIZE) {
		len = IOPLOG_SIZE;
	}
	for (i = ioplog_shown & ~3; i < len; i += 4) {   /* by words: the text is word-aligned */
		*(unsigned int *)&ioplog_text[i] = *(volatile unsigned int *)&ioplog->text[i];
	}
	cpu_set_status(sr);

	/* a line not ended yet waits for the next call */
	n = 0;
	for (i = ioplog_shown; i < len; i++) {
		if (ioplog_text[i] != '\n') {
			if (n < IOPLOG_LINE) {
				line[n++] = ioplog_text[i];
			}
			continue;
		}
		line[n] = '\0';
		dbg_put_line(line);
		n = 0;
		ioplog_shown = i + 1;
	}
	if (lost != ioplog_lost) {
		dbg_printf("ioplog: %u bytes lost\n", lost);
		ioplog_lost = lost;
	}
}
#endif
