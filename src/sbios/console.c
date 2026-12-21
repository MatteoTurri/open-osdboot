/*
 * The console stubs discard output and return NUL on input.
 */
#include "sbios.h"

int sbcall_getchar(void *arg)
{
	return 0;
}

int sbcall_putchar(void *arg)
{
	return 0;
}
