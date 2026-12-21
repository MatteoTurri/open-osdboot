#ifndef ROMOSD_H
#define ROMOSD_H

/*
 * romosd: what the console reports about itself, and the way out through
 * the launcher.
 */

/* rom0:ROMVER, "0160EC20010704": the version, the region ('T' on a
   development tool), the type ('D' on a development console) and the date */
#define ROMVER_REGION   4
#define ROMVER_TYPE     5
#define ROMVER_LEN      14

#define ROMOSD_VER_SIZE 16
#define ROMOSD_ID_SIZE  32      /* encoded ROM and drive IDs */

/* where a program was found */
#define ROMOSD_ROM      0
#define ROMOSD_HDD      1

int romosd_init(void);
int romosd_get_model(char *buf);
int romosd_get_mvid(char *buf);
int romosd_get_cfgid(char *buf);
int romosd_get_romid(char *buf);
int romosd_get_ps1drv_id(char *buf, int where);
int romosd_get_ps1drv_ver(char *buf, int where);
int romosd_get_ps1drv_path(char *buf);
int romosd_get_dvdplayer_region(void);
int romosd_get_dvdplayer_id(char *buf, int where);
int romosd_get_dvdplayer_ver(char *buf, int where);
int romosd_get_dvdplayer_path(char *buf);
void romosd_exec(int argc, char **argv, int skip_mc, int skip_hdd, int skip_forbid) __attribute__((noreturn));

int ini_get_value(char *text, char *section, char *key, char *value, int size);
int find_hdd_program(char *name, char *path, char *id, char *ver, int *major, int *minor);
int find_ps1drv(void);
int find_dvdplayer(void);

#endif /* ROMOSD_H */
