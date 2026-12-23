/* Debugging help of the ATA driver. */

#include <types.h>
#include <stdio.h>
#include "atadpriv.h"

/*
 * Prints a string of the IDENTIFY data: its words hold two characters each,
 * the first one in the high byte.
 */
void ata_print_ident_string(u_short *data, int len)
{
	char *p = (char *)data;

	while (len) {
		putchar(p[1]);
		putchar(p[0]);
		p += 2;
		len -= 2;
	}
	putchar('\n');
}

#if OSDBOOT_DEBUG
/* Copies a string of the IDENTIFY data into buf, without its trailing spaces. */
void ata_get_ident_string(char *buf, u_short *data, int len)
{
	int i;

	for (i = 0; i < len; i += 2) {
		buf[i] = data[i / 2] >> 8;
		buf[i + 1] = data[i / 2];
	}
	while (len > 0 && buf[len - 1] == ' ') {
		len--;
	}
	buf[len] = '\0';
}
#endif
