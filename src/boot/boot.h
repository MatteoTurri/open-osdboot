#ifndef BOOT_H
#define BOOT_H

/*
 * The boot sequence (boot.c) and the entry point (main.c).
 */

struct boot_param;
struct ps2_sysconf;
struct font;

extern struct boot_param boot_param;
extern struct font *boot_font;

/* boot.c */
void boot_start(struct boot_param *bp);
int boot_check_root(const char *root);
void boot_splash(int display);
int boot_prepare(void *arg, char *msg, int size);
int pfs_mount(struct boot_param *bp);
int pfs_umount(struct boot_param *bp);
char *romver_read(void);
int romver_is_tool(void);
void sysconf_get(struct ps2_sysconf *sc);

/* main.c */
void boot_abort(const char *fmt, ...);
void str_escape_cat(int size, char *buf, const char *src, const char *set);
int boot_read_cnf(struct boot_param *bp, int dev);

#endif /* BOOT_H */
