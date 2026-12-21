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
