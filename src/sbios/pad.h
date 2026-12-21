/* Controller arguments for SBIOS calls 80 to 95. */

#ifndef SBIOS_PAD_H
#define SBIOS_PAD_H

/* calls through padman: arguments in sbr_common_arg.arg */

struct sbr_pad_init_arg {
	int mode;                   /* unused, but part of the layout */
};

struct sbr_pad_portopen_arg {
	int port;
	int slot;
	void *addr;
};

struct sbr_pad_portclose_arg {
	int port;
	int slot;
};

struct sbr_pad_setmainmode_arg {
	int port;
	int slot;
	int offs;
	int lock;
};

struct sbr_pad_setactdirect_arg {
	int port;
	int slot;
	const unsigned char *data;
};

struct sbr_pad_setactalign_arg {
	int port;
	int slot;
	const unsigned char *data;
};

struct sbr_pad_pressmode_arg {
	int port;
	int slot;
};

/* synchronous calls on the most recent frame */

struct sb_pad_read_arg {
	int port;
	int slot;
	unsigned char *rdata;
};

struct sb_pad_getstate_arg {
	int port;
	int slot;
};

struct sb_pad_getreqstate_arg {
	int port;
	int slot;
};

struct sb_pad_infoact_arg {
	int port;
	int slot;
	int actno;
	int term;
};

struct sb_pad_infocomb_arg {
	int port;
	int slot;
	int listno;
	int offs;
};

struct sb_pad_infomode_arg {
	int port;
	int slot;
	int term;
	int offs;
};

#endif /* SBIOS_PAD_H */
