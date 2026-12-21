/*
 * The user options kept in mc0:/BWLINUX/p2lboot.opt: defaults, reading,
 * writing back and printing.
 */

#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include "osd.h"
#include "dbg.h"
#include "util.h"
#include "cnf.h"
#include "gfx/gs.h"
#include "ui/msg.h"

#ifdef OPT_DEBUG
#define DPRINTF(args)   dbg_printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

enum opt_type {
	OPT_INT,
	OPT_ENUM,
	OPT_STRING,
};

struct opt_enum {
	const char *name;
	int value;
};

/* One option, stored at offset in the boot parameters. */
struct opt {
	const char *name;
	int type;       /* OPT_* */
	int offset;
	void *arg;      /* OPT_ENUM: the values; OPT_STRING: the size */
	int def;        /* default value, a pointer for OPT_STRING */
};

#define OPT_VAL(bp, i)  ((char *)(bp) + opt_tab[i].offset)

static struct opt_enum opt_display[] = {
	{ "ntsc", DISPLAY_NTSC },
	{ "vga", DISPLAY_VESA },
	{ "pal", DISPLAY_PAL },
	{ "", -1 },
	{ NULL, 0 },
};

static struct opt opt_tab[] = {
	{ "timeout", OPT_INT, offsetof(struct boot_param, timeout), NULL, -1 },
	{ "display", OPT_ENUM, offsetof(struct boot_param, display), opt_display, DISPLAY_VESA },
};

/* Returns the character after the leading digits of s, -1 if there are none. */
static char skip_digits(const char *s)
{
	if (!(*s >= '0' && *s <= '9')) {
		return -1;
	}
	for (s++; *s >= '0' && *s <= '9'; s++) {
	}
	return *s;
}

static const char *opt_enum_name(struct opt_enum *tab, int value, int def, int *found)
{
	int i;

	if (found != NULL) {
		*found = 1;
	}
	for (i = 0; tab[i].name != NULL; i++) {
		if (tab[i].value == value) {
			return tab[i].name;
		}
	}
	if (found != NULL) {
		*found = 0;
	}
	for (i = 0; tab[i].name != NULL; i++) {
		if (tab[i].value == def) {
			return tab[i].name;
		}
	}
	(*osd_abort)("aborted");
	return NULL;
}

static int opt_enum_value(struct opt_enum *tab, const char *name, int def, int *found)
{
	int i;

	if (found != NULL) {
		*found = 1;
	}
	for (i = 0; tab[i].name != NULL; i++) {
		if (strcasecmp(tab[i].name, name) == 0) {
			return tab[i].value;
		}
	}
	if (found != NULL) {
		*found = 0;
	}
	return def;
}

void opt_print(struct boot_param *bp)
{
	unsigned int i;

	DPRINTF(("opt_print\n"));
	for (i = 0; i < ARRAY_COUNT(opt_tab); i++) {
		switch (opt_tab[i].type) {
		case OPT_INT:
			dbg_printf("p2lb: config: %s=%d\n", opt_tab[i].name, *(int *)OPT_VAL(bp, i));
			break;
		case OPT_ENUM:
			dbg_printf("p2lb: config: %s='%s'\n", opt_tab[i].name,
			    opt_enum_name(opt_tab[i].arg, *(int *)OPT_VAL(bp, i), opt_tab[i].def, NULL));
			break;
		case OPT_STRING:
			dbg_printf("p2lb: config: %s='%s'\n", opt_tab[i].name, OPT_VAL(bp, i));
			break;
		}
	}
}

void opt_default(struct boot_param *bp)
{
	unsigned int i;

	DPRINTF(("opt_default\n"));
	for (i = 0; i < ARRAY_COUNT(opt_tab); i++) {
		switch (opt_tab[i].type) {
		case OPT_INT:
		case OPT_ENUM:
			*(int *)OPT_VAL(bp, i) = opt_tab[i].def;
			break;
		case OPT_STRING:
			strncpy(OPT_VAL(bp, i), (char *)opt_tab[i].def, (int)opt_tab[i].arg);
			((char *)bp)[opt_tab[i].offset + (int)opt_tab[i].arg - 1] = '\0';
			break;
		}
	}
}

int opt_save(struct boot_param *bp)
{
	char buf[BOOT_LINE_SIZE];
	FIO *fp;
	unsigned int i;

	DPRINTF(("opt_save\n"));
	fp = fio_fopen(OPT_PATH, "w");
	if (fp == NULL) {
		if (bp->error >= BOOT_ERR_NONE) {
			bp->error = BOOT_ERR_WARN;
			msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_PREF_OPEN);
		}
		return -1;
	}
	for (i = 0; i < ARRAY_COUNT(opt_tab); i++) {
		switch (opt_tab[i].type) {
		case OPT_INT:
			if (*(int *)OPT_VAL(bp, i) == opt_tab[i].def) {
				sprintf(buf, "%s=\n", opt_tab[i].name);
			} else {
				sprintf(buf, "%s=%d\n", opt_tab[i].name, *(int *)OPT_VAL(bp, i));
			}
			break;
		case OPT_ENUM:
			sprintf(buf, "%s=%s\n", opt_tab[i].name,
			    opt_enum_name(opt_tab[i].arg, *(int *)OPT_VAL(bp, i), opt_tab[i].def, NULL));
			break;
		case OPT_STRING:
			sprintf(buf, "%s=%s\n", opt_tab[i].name, OPT_VAL(bp, i));
			break;
		}
		fio_write(fp, buf, strlen(buf));
	}
	fio_close(fp);
	return 0;
}

/* Reads name=value pairs up to the first empty line. A # starts a comment. */
int opt_parse(struct boot_param *bp, int (*gets)(FIO *fp, char *buf, int size), FIO *fp)
{
	char buf[BOOT_LINE_SIZE];
	int found;
	char *p, *name, *val;
	int line, n;
	unsigned int i;

	for (line = 1; (n = (*gets)(fp, buf, sizeof(buf))) > 0; line++) {
		if (n >= sizeof(buf)) {
			if (bp->error >= BOOT_ERR_WARN) {
				bp->error = BOOT_ERR_FAIL;
				msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_PREF_LINE_LONG,
				    msg_tmpstr("%d", line));
			}
			continue;
		}
		p = strchr(buf, '#');
		if (p != NULL) {
			*p = '\0';
		}
		p = buf;
		val = NULL;
		while (isspace(*p)) {
			p++;
		}
		if (*p == '\0') {
			continue;
		}
		name = p;
		while (!isspace(*p) && *p != '\0' && *p != '=') {
			p++;
		}
		if (*p != '\0') {
			if (*p == '=') {
				*p++ = '\0';
			} else {
				*p++ = '\0';
				while (isspace(*p)) {
					p++;
				}
				if (*p == '\0') {
					goto lookup;
				}
				if (*p++ != '=') {      /* NOTE: bug: the message shows the character after it */
					if (bp->error >= BOOT_ERR_WARN) {
						bp->error = BOOT_ERR_FAIL;
						msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_PREF_CHAR,
						    msg_tmpstr("%d", line), msg_tmpstr("0x%02x", *p));
					}
					continue;
				}
			}
			while (isspace(*p)) {
				p++;
			}
			for (val = p; *p != '\0'; p++) {
			}
			while (val < p && isspace(*--p)) {
				*p = '\0';
			}
		}
lookup:
		for (i = 0; i < ARRAY_COUNT(opt_tab); i++) {
			if (strcasecmp(name, opt_tab[i].name) == 0) {
				break;
			}
		}
		if (i == ARRAY_COUNT(opt_tab)) {
			if (bp->error >= BOOT_ERR_WARN) {
				bp->error = BOOT_ERR_FAIL;
				msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_PREF_TERM, msg_tmpstr("%d", line),
				    name);
			}
			continue;
		}
		switch (opt_tab[i].type) {
		case OPT_INT:
			if (val == NULL || *val == '\0') {
				*(int *)OPT_VAL(bp, i) = opt_tab[i].def;
			} else if (skip_digits(val) != '\0') {
				if (bp->error >= BOOT_ERR_WARN) {
					bp->error = BOOT_ERR_FAIL;
					msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_PREF_VALUE,
					    msg_tmpstr("%d", line), val);
				}
				continue;
			} else {
				*(int *)OPT_VAL(bp, i) = atoi(val);
			}
			break;
		case OPT_ENUM: /* NOTE: bug: a bare option name passes NULL to strcasecmp */
			n = opt_enum_value(opt_tab[i].arg, val, opt_tab[i].def, &found);
			if (!found) {
				if (bp->error >= BOOT_ERR_WARN) {
					bp->error = BOOT_ERR_FAIL;
					msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_PREF_VALUE,
					    msg_tmpstr("%d", line), val);
				}
				continue;
			}
			*(int *)OPT_VAL(bp, i) = n;
			break;
		case OPT_STRING:
			strncpy(OPT_VAL(bp, i), val, (int)opt_tab[i].arg);
			((char *)bp)[opt_tab[i].offset + (int)opt_tab[i].arg - 1] = '\0';
			break;
		}
	}
	if (n != 0) {
		if (bp->error >= BOOT_ERR_WARN) {
			bp->error = BOOT_ERR_FAIL;
			msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_PREF_IO, msg_tmpstr("%d", line));
		}
		return -1;
	}
	return 0;
}
