#ifndef CNF_H
#define CNF_H

/*
 * The configuration files: the entries of p2lboot.cnf and the signature
 * of the chosen one (cnf.c), and the user options of p2lboot.opt (opt.c).
 */

#include "fs/fio.h"

/* the folder of osdboot's files, and those of them on the memory card */
#define CNF_DIR         "/BWLINUX"
#define OPT_PATH        "mc0:" CNF_DIR "/p2lboot.opt"
#define SIG_PATH        "mc0:" CNF_DIR "/p2lboot.sig"

struct boot_param;
struct cnf_entry;

/* cnf.c */
int opt_load(struct boot_param *bp);
int cnf_load(struct boot_param *bp, int dev);
int cnf_copy(struct boot_param *bp, int dev);
void cnf_print(struct cnf_entry *e);
void cnf_entry_sig(struct cnf_entry *e, char *sig, int size);
int sig_save(struct boot_param *bp);
int sig_load(struct boot_param *bp);
void cnf_entries(struct cnf_entry ***tab, int *count);
void cnf_pool_swap(void);

/* opt.c */
void opt_print(struct boot_param *bp);
void opt_default(struct boot_param *bp);
int opt_save(struct boot_param *bp);
int opt_parse(struct boot_param *bp, int (*gets)(FIO *fp, char *buf, int size), FIO *fp);

#endif /* CNF_H */
