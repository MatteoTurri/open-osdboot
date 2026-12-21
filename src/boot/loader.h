#ifndef LOADER_H
#define LOADER_H

/*
 * The kernel loader: a thread that reads the kernel and the initrd into
 * the load buffer while the menu runs, and the jump into the kernel.
 */

struct ps2_bootinfo;
struct reloc_info;

#define BOOT_PATH_SIZE  0x400
#define BOOT_MSG_SIZE   0x400

enum ld_state {
	LD_READY = 1,       /* created, nothing loaded */
	LD_INVALID,         /* never set */
	LD_LOADING,
	LD_STOPPING,        /* asked to stop while loading */
	LD_ABORTING,        /* ld_start waits for the thread to stop */
	LD_STOPPED,
	LD_FAILED,
	LD_BOOTING,         /* ld_boot waits for the load to finish */
	LD_LOADED,
	LD_CLOSED           /* after cleanup */
};

/* ld_progress returns a percentage or a negative status. */
#define LD_PROGRESS_IDLE        (-1)    /* not started */
#define LD_PROGRESS_ERROR       (-2)
#define LD_PROGRESS_DONE        100

struct loader {
	enum ld_state state;
	int thid;
	int done_sema;      /* signals a waiting ld_start or ld_boot */
	int sema;           /* guards the state */
	char kernel[BOOT_PATH_SIZE];
	char initrd[BOOT_PATH_SIZE];
	unsigned int entry;         /* of the kernel */
	char msg[BOOT_MSG_SIZE];    /* error text for the menu, if available */
	int stack_size;
	void *stack;
	int total;          /* the size of the files */
	int loaded;         /* bytes read, including passes over the inflated image */
	int lang;
	int (*prepare)(void *arg, char *msg, int size);
	void *arg;
	char *heap;         /* free memory after the image */
	char *heap_end;
	unsigned int base;  /* where address 0 of the image is loaded */
	unsigned int lo;    /* address of the first section read from the file */
	int hi;             /* first address past the image, including BSS and any initrd */
};

int ld_create(struct loader *ld, int prio, void *stack, int stack_size, int lang,
    int (*prepare)(void *arg, char *msg, int size), void *arg, char *buf, int size);
int ld_start(struct loader *ld, const char *kernel, const char *initrd);
int ld_stop(struct loader *ld);
int ld_cleanup(struct loader *ld);
int ld_boot(struct loader *ld, struct ps2_bootinfo *bi, struct reloc_info *sbios);
int ld_stopping(struct loader *ld);
int ld_progress(struct loader *ld);
int ld_clear_error(struct loader *ld);

/* resets the SIF for the kernel, which sets it up again */
void sif_stop(void);

#endif /* LOADER_H */
