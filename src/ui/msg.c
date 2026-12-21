/*
 * Messages of the boot screens, in English and Japanese, and a scratch
 * buffer for strings formatted on the fly.
 */

#include <stdarg.h>
#include <stdio.h>
#include "msg.h"
#include "boot/dbg.h"
#include "boot/util.h"

static char msg_buf[1000];
static char *msg_bufp = msg_buf;
int msg_lang = MSG_ENGLISH;
int msg_unused = 0;     /* unused, but part of the layout */

/* Appends a temporary string. Formatting a known message resets the buffer. */
char *msg_tmpstr(const char *fmt, ...)
{
	va_list ap;
	char *s;

	s = msg_bufp;
	va_start(ap, fmt);
	msg_bufp += vsprintf(s, fmt, ap) + 1;
	if (msg_bufp >= msg_buf + sizeof(msg_buf)) {
		dbg_printf("msg: temporally string buffer overflow\n");
		(*osd_abort)("aborted");
	}
	va_end(ap);
	return s;
}

/* Falls back to English, then to def if neither translation exists. */
const char *msg_find(int lang, int id, const char *def)
{
	int i;

	if (lang == MSG_CURRENT) {
		lang = msg_lang;
	}
	for (i = 0; i < msg_count; i++) {
		if (msg_tab[i].lang == lang && msg_tab[i].id == id) {
			break;
		}
	}
	if (i >= msg_count) {
		for (i = 0; i < msg_count; i++) {
			if (msg_tab[i].lang == MSG_ENGLISH && msg_tab[i].id == id) {
				break;
			}
		}
		if (i >= msg_count) {
			return def;
		}
	}
	return msg_tab[i].text;
}

#define MSG_MAXARGS     32

/* Substitutes string arguments by number, starting at %1. The semicolon
   after the number is optional. */
void msg_vformat(char *buf, int size, int lang, int id, va_list ap)
{
	char *end;
	const char *s;
	const char *a;
	char *args[MSG_MAXARGS];
	int i;
	int n;

	end = buf + size - 1;
	s = msg_find(lang, id, NULL);
	if (s == NULL) {
		sprintf(buf, "Message %d", id);
		return;
	}
	/* Reads every slot even when the caller supplied fewer arguments. */
	for (i = 0; i < MSG_MAXARGS; i++) {
		args[i] = va_arg(ap, char *);
	}
	while (*s != '\0' && buf < end) {
		while (*s != '\0' && *s != '%' && buf < end) {
			*buf++ = *s++;
		}
		if (*s == '%') {
			s++;
			n = 0;
			while (*s >= '0' && *s <= '9') {
				n = n * 10 + *s++ - '0';
			}
			if (*s == ';') {
				s++;
			}
			if (n > 0 && n < MSG_MAXARGS) {
				for (a = args[n - 1]; *a != '\0' && buf < end;) {
					*buf++ = *a++;
				}
			}
		}
	}
	*buf = '\0';
	msg_bufp = msg_buf;
}

void msg_format(char *buf, int size, int lang, int id, ...)
{
	va_list ap;

	va_start(ap, id);
	msg_vformat(buf, size, lang, id, ap);
	va_end(ap);
}
