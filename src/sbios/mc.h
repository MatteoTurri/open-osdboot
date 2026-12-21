/* Memory card calls 145 to 160, passed in sbr_common_arg.arg. */

#ifndef SBIOS_MC_H
#define SBIOS_MC_H

struct sbr_mc_open_arg {
	int port;
	int slot;
	const char *name;
	int mode;
};

struct sbr_mc_mkdir_arg {
	int port;
	int slot;
	const char *name;
};

struct sbr_mc_close_arg {
	int fd;
};

struct sbr_mc_seek_arg {
	int fd;
	int offset;
	int mode;
};

struct sbr_mc_read_arg {
	int fd;
	void *buff;
	int size;
};

struct sbr_mc_write_arg {
	int fd;
	void *buff;
	int size;
};

struct sbr_mc_getinfo_arg {
	int port;
	int slot;
	int *type;
	int *free;
	int *format;
};

struct sbr_mc_getdir_arg {
	int port;
	int slot;
	const char *name;
	unsigned int mode;
	int maxent;
	void *table;
};

struct sbr_mc_format_arg {
	int port;
	int slot;
};

struct sbr_mc_delete_arg {
	int port;
	int slot;
	const char *name;
};

struct sbr_mc_flush_arg {
	int fd;
};

struct sbr_mc_setfileinfo_arg {
	int port;
	int slot;
	const char *name;
	const char *info;
	unsigned int valid;
};

struct sbr_mc_rename_arg {
	int port;
	int slot;
	const char *org;
	const char *new;
};

struct sbr_mc_unformat_arg {
	int port;
	int slot;
};

struct sbr_mc_getentspace_arg {
	int port;
	int slot;
	const char *path;
};

/* Call 160 passes a request straight to mcserv. */
#define MC_CALL_WBDC    0x01    /* write back and invalidate the data cache before sending */

struct sbr_mc_call_arg {
	unsigned int flags;
	unsigned int fno;
	void *send;
	int ssize;
	void *receive;
	int rsize;
};

#endif /* SBIOS_MC_H */
