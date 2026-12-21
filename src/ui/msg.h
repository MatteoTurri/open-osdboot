#ifndef MSG_H
#define MSG_H

/*
 * Boot screen messages and their string arguments.
 */

#include <stdarg.h>

/* languages */
#define MSG_CURRENT     0       /* to msg_find() and msg_format() */
#define MSG_ENGLISH     1
#define MSG_JAPANESE    2

/* Message numbers and arguments in calling order. */
enum {
	TXT_YES,
	TXT_NO,
	TXT_OK,
	TXT_CANCEL,
	TXT_ENTER,
	TXT_BACK,
	TXT_NO_ENTRY,               /* entry name */
	TXT_INSTALL,
	TXT_BOOT,
	TXT_BOOT_RESTORE,
	TXT_SELECT_ENTRY,
	TXT_LOADING,
	TXT_CANNOT_START,
	TXT_PRESS_RESET,
	TXT_INSTALL_HELP,
	TXT_CHANGE_DISC,
	TXT_CHECKING_DISC,
	TXT_CANCELED,
	TXT_NO_ROOT,
	TXT_INSERT_DISC,            /* disc label */
	TXT_NO_DISC,                /* disc label */
	TXT_WRONG_DISC,             /* disc label */
	TXT_DISC1,
	TXT_DISC2,
	TXT_MC_NO_ENTRY,
	TXT_PREF_LOADED,
	TXT_MC_UNEXPECTED,
	TXT_MC_NOT_FOUND,
	TXT_MC_SLOT1,
	TXT_NO_ENTRY_SPECIFIED,
	TXT_NO_VERSION,             /* image set name */
	TXT_MODULES,
	TXT_SBIOS,
	TXT_LOADER_INIT,
	TXT_KERNEL_OPEN,            /* kernel file name */
	TXT_KERNEL_SIZE,            /* kernel file name */
	TXT_KERNEL_READ,            /* kernel file name */
	TXT_KERNEL_LARGE,           /* kernel file name */
	TXT_KERNEL_INVALID,         /* kernel file name */
	TXT_INITRD_OPEN,            /* disk image file name */
	TXT_INITRD_SIZE,            /* disk image file name */
	TXT_INITRD_READ,            /* disk image file name */
	TXT_INITRD_LARGE,           /* disk image file name */
	TXT_INITRD_INVALID,         /* disk image file name */
	TXT_ELF_HEADER,             /* kernel file name */
	TXT_NOT_ELF,                /* kernel file name */
	TXT_KERNEL_CRC,             /* kernel file name */
	TXT_OPTIONS_LONG,
	TXT_PREF_OPEN,
	TXT_PREF_LINE_LONG,         /* line number */
	TXT_PREF_CHAR,              /* line number, character code */
	TXT_PREF_TERM,              /* line number, option name */
	TXT_PREF_VALUE,             /* line number, option value */
	TXT_PREF_IO,                /* line number */
	TXT_FILE_IO,                /* file name */
	TXT_TOO_MANY_ENTRIES,
	TXT_MC_SERVICE,
	TXT_MC_FORMAT,
	TXT_FILE_OPEN,              /* file name */
	TXT_MC_UNFORMATTED,
	TXT_MC_FULL,
	TXT_MC_ERROR
};

struct msg {
	int lang;
	int id;                     /* TXT_* */
	const char *text;
};

extern struct msg *msg_tab;
extern int msg_count;
extern int msg_lang;

char *msg_tmpstr(const char *fmt, ...);
const char *msg_find(int lang, int id, const char *def);
void msg_vformat(char *buf, int size, int lang, int id, va_list ap);
void msg_format(char *buf, int size, int lang, int id, ...);

#endif /* MSG_H */
