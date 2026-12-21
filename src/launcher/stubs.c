/*
 * The launcher's output stubs discard the format string and all arguments.
 * They keep the C library's printf out of the launcher.
 */

void kprintf()
{}

void scePrintf()
{}

/* The caller ignores the return value. */
int printf()
{}
