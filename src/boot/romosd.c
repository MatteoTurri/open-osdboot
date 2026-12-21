/*
 * romosd: what the console reports about itself (the ROM version and IDs,
 * the model, modules.cnf, the PS1 driver and the DVD player), and the way
 * out to another program through the launcher.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <eekernel.h>
#include <sifrpc.h>
#include <sifdev.h>
#include <libcdvd.h>
#include "cpu.h"
#include "romosd.h"
#include "libdes.h"

#ifdef ROMOSD_DEBUG
#define DPRINTF(args)   printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

#define SCE_EIO         5

#define PROGRAM_ID_SIZE     16
#define PROGRAM_PATH_SIZE   256

static char romosd_model[24];
static u_char romosd_mv[8];
static char romosd_mvid[ROMOSD_ID_SIZE];
static char romosd_cfgid[160];
static char romosd_romver[16];
static char romosd_romid[ROMOSD_ID_SIZE];
static char ps1drv_rom_id[PROGRAM_ID_SIZE];
static char ps1drv_rom_ver[ROMOSD_VER_SIZE];
static char ps1drv_hdd_id[PROGRAM_ID_SIZE];
static char ps1drv_hdd_ver[ROMOSD_VER_SIZE];
static char ps1drv_path[PROGRAM_PATH_SIZE];
static int dvdplayer_region;         /* the region letter of rom1:DVDID */
static char dvdplayer_rom_id[PROGRAM_ID_SIZE];
static char dvdplayer_rom_ver[ROMOSD_VER_SIZE];
static char dvdplayer_hdd_id[PROGRAM_ID_SIZE];
static char dvdplayer_hdd_ver[ROMOSD_VER_SIZE];
static char dvdplayer_path[PROGRAM_PATH_SIZE];
static char modules_cnf[0x800] __attribute__((aligned(EE_CACHE_LINE_SIZE)));

/* Turn the hex or octal digit character in c into its value, 0 if c is not one. */
#define HEXDIGIT(c)                     \
    if (c >= '0' && c <= '9') {         \
        c -= '0';                       \
    } else if (c >= 'A' && c <= 'F') {  \
        c -= 'A' - 10;                  \
    } else if (c >= 'a' && c <= 'f') {  \
        c -= 'a' - 10;                  \
    } else {                            \
        c = 0;                          \
    }
#define OCTDIGIT(c)                     \
    if (c >= '0' && c <= '7') {         \
        c -= '0';                       \
    } else {                            \
        c = 0;                          \
    }

/* Reads key=value in [section] of an ini-style text (any line when section is
   NULL) into value, with C escapes; returns its size with the NUL, or -1. */
int ini_get_value(char *text, char *section, char *key, char *value, int size)
{
	size_t seclen, keylen;
	int insec;
	int pos;
	int n;
	char c;
	int ch;
	u_char c1, c2;

	insec = 0;
	seclen = section != NULL ? strlen(section) : 0;
	keylen = key != NULL ? strlen(key) : 0;
	pos = 0;
	while (text[pos] != '\0') {
		if (section != NULL) {
			if (text[pos] == '[') {
				if (memcmp(&text[pos + 1], section, seclen) == 0 && text[pos + 1 + seclen] == ']') {
					insec = 1;
				} else {
					insec = 0;
				}
			}
		} else {
			insec = 1;
		}
		if (insec && memcmp(&text[pos], key, keylen) == 0) {
			pos += keylen;
			if (text[pos] == '=') {
				pos++;
				for (n = 0; (ch = text[pos]) != '\0' && n < size; n++) {
					c = ch;
					pos++;
					if (c == '\r' || c == '\n' || c == '\0') { /* redundant as written */
						break;
					}
					if (c == '\\') {
						c = text[pos++];
						if (c == '\r' || c == '\n' || c == '\0') {
							break;
						}
						switch (c) {
						case 'a':
							c = '\a';
							break;
						case 'b':
							c = '\b';
							break;
						case 't':
							c = '\t';
							break;
						case 'n':
							c = '\n';
							break;
						case 'r':
							c = '\r';
							break;
						case 'x':
							c1 = text[pos++];
							c2 = text[pos++];
							HEXDIGIT(c1);
							HEXDIGIT(c2);
							c = c1 << 4 | c2;
							break;
						case 'o': {
							u_char d1, d2, d3;

							d1 = text[pos++];
							d2 = text[pos++];
							d3 = text[pos++];
							OCTDIGIT(d1);
							OCTDIGIT(d2);
							OCTDIGIT(d3);
							c = d1 || d2 || d3; /* NOTE: bug: yields 0 or 1 */
							break;
						}
						}
					}
					value[n] = c;
				}
				if (n == size) {
					value[0] = '\0';
					return -1;
				}
				value[n] = '\0';
				return n + 1;
			}
		}
		while ((c = text[pos]) != '\0') {
			if (c == '\n') {
				pos++;
				break;
			}
			pos++;
		}
	}
	return -1;
}

#define IS_DIGIT(c)     ((c) >= '0' && (c) <= '9')

/* Parses a "major.minor" version; region gets the character after it. */
static inline int parse_version(char *s, int *major, int *minor, int *region)
{
	*major = atoi(s);
	while (IS_DIGIT(*s)) {
		s++;
	}
	if (*s != '.') {
		*major = *minor = *region = 0; /* NOTE: bug: region can be NULL */
		return -1;
	}
	s++;
	*minor = atoi(s);
	while (IS_DIGIT(*s)) {
		s++;
	}
	if (region != NULL) {
		*region = *s;
	}
	return 0;
}

/* A program installed on the HDD: its directory, from modules.cnf, and its
   name.id and name.ver files there. Returns 1 when all are found. */
int find_hdd_program(char *name, char *path, char *id, char *ver, int *major, int *minor)
{
	char file[64];
	char dir[64];
	char idbuf[PROGRAM_ID_SIZE];
	char verbuf[ROMOSD_VER_SIZE];
	int maj, min;
	int ret;
	int fd;

	if (path != NULL) {
		*path = '\0';
	}
	if (id != NULL) {
		*id = '\0';
	}
	if (ver != NULL) {
		*ver = '\0';
	}
	if (major != NULL) {
		*major = 0;
	}
	if (minor != NULL) {
		*minor = 0;
	}
	memset(idbuf, 0, sizeof(idbuf));
	memset(verbuf, 0, sizeof(verbuf));
	if (ini_get_value(modules_cnf, name, "Path", dir, sizeof(dir)) < 0) {
		return 0;
	}
	sprintf(file, "pfs0:%s%s.id", dir, name);
	fd = sceOpen(file, SCE_RDONLY);
	if (fd < 0) {
		return 0;
	}
	ret = sceRead(fd, idbuf, sizeof(idbuf) - 1);
	sceClose(fd);
	if (ret < 0) {
		return 0;
	}
	idbuf[ret] = '\0';
	ret = parse_version(idbuf, &maj, &min, NULL);
	if (ret < 0) {
		return 0;
	}
	sprintf(file, "pfs0:%s%s.ver", dir, name);
	fd = sceOpen(file, SCE_RDONLY);
	if (fd < 0) {
		return 0;
	}
	ret = sceRead(fd, verbuf, sizeof(verbuf) - 1);
	sceClose(fd);
	if (ret < 0) {
		return 0;
	}
	verbuf[ret] = '\0';
	if (id != NULL) {
		strcpy(id, idbuf);
	}
	if (ver != NULL) {
		strcpy(ver, verbuf);
	}
	if (path != NULL) {
		strcpy(path, dir);
	}
	if (major != NULL) {
		*major = maj;
	}
	if (minor != NULL) {
		*minor = min;
	}
	return 1;
}

static int get_model(void);

static inline u_long des64_encrypt_block(u_long *ks, u_long data)
{
	u_long x, l, r;
	int i;

	x = des_ip(data);
	l = x & 0xffffffff00000000;
	r = x << 32;
	for (i = 0; i < DES_ROUNDS; i++) {
		x = des_perm(des_sbox((des_expand(r) ^ ks[i]) >> 16)) ^ l;
		l = r;
		r = x;
	}
	return des_fp(r | (l >> 32));
}

static inline u_long des64_decrypt_block(u_long *ks, u_long data)
{
	u_long x, l, r;
	int i;

	x = des_ip(data);
	l = x & 0xffffffff00000000;
	r = x << 32;
	for (i = DES_ROUNDS - 1; i >= 0; i--) {
		x = des_perm(des_sbox((des_expand(r) ^ ks[i]) >> 16)) ^ l;
		l = r;
		r = x;
	}
	return des_fp(r | (l >> 32));
}

static inline void des64_ecb_encrypt(u_long key, u_long *buf, int len)
{
	u_long ks[DES_ROUNDS];
	int i;

	des_setkey(ks, key);
	for (i = 0; i < len / 8; i++) {
		buf[i] = des64_encrypt_block(ks, buf[i]);
	}
}

static inline void des64_ecb_decrypt(u_long key, u_long *buf, int len)
{
	u_long ks[DES_ROUNDS];
	int i;

	des_setkey(ks, key);
	for (i = 0; i < len / 8; i++) {
		buf[i] = des64_decrypt_block(ks, buf[i]);
	}
}

static inline void des64_cbc_encrypt(u_long key, u_long *buf, int len, u_long iv)
{
	u_long ks[DES_ROUNDS];
	int i;

	des_setkey(ks, key);
	for (i = 0; i < len / 8; i++) {
		iv = des64_encrypt_block(ks, iv ^ buf[i]);
		buf[i] = iv;
	}
}

/* the keys of the IDs and of modules.cnf */
#define ROMID_KEY       0xc0bdc3c023dab921
#define MVID_KEY        0x8453cbd12cc43ab9
#define CFGID_KEY       0xcd0410122112370f
#define CFGID_IV        0x89cadb4202ab5627
#define MODCNF_KEY      0x62af55c4f3db89a0

#define CFG_RETRY_MASK  0x09    /* drive status bits that cause a retry */
#define CFG_BLOCK_SIZE  15      /* of the drive controller's config */
#define CFGID_NBLOCKS   7
#define CFGID_LEN       (CFGID_NBLOCKS * CFG_BLOCK_SIZE)
#define CFGID_ENC_LEN   112     /* CFGID_LEN in whole DES blocks */

/* Collects what the console reports about itself: the ROM version and ID,
   the drive controller's version and config IDs, the model, modules.cnf,
   and the PS1 driver and DVD player versions. */
int romosd_init(void)
{
	u_int stat;
	int fd;
	int len;
	int ret;

	/* ROM ID: two encrypted blocks and two trailing bytes, encoded together */
	memset(romosd_romver, 0, sizeof(romosd_romver));
	fd = sceOpen("rom0:ROMVER", SCE_RDONLY);
	if (fd >= 0) {
		u_char romid[18];

		memset(romid, 0, sizeof(romid));
		sceRead(fd, romid, sizeof(romid));
		memcpy(romosd_romver, romid, sizeof(romosd_romver));
		des64_ecb_encrypt(ROMID_KEY, (u_long *)romid, sizeof(romid));
		base64_encode(romosd_romid, romid, sizeof(romid));
		sceClose(fd);
	}
	fd = sceOpen("rom0:ADDDRV", SCE_RDONLY);
	if (fd >= 0) {
		sceClose(fd);
		sceSifLoadModule("rom0:ADDDRV", 0, NULL);
	}
	/* drive ID: one encrypted block followed by a zero byte */
	{
		u_char mvid[9];

		sceCdMV(romosd_mv, &stat);
		mvid[0] = romosd_mv[1] ^ 0xcb;
		mvid[1] = 0xcb;
		mvid[2] = 0x24;
		mvid[3] = romosd_mv[0] ^ 0xbd;
		mvid[4] = 0xd2;
		mvid[5] = romosd_mv[3] ^ 0x44;
		mvid[6] = romosd_mv[2] ^ 0xec;
		mvid[7] = 0x85;
		mvid[8] = 0;
		des64_ecb_encrypt(MVID_KEY, (u_long *)mvid, sizeof(mvid));
		base64_encode(romosd_mvid, mvid, sizeof(mvid));
	}
	/* the ID of the console's configuration: blocks of the drive
       controller's config from block 1, encrypted, in base64 */
	{
		u_char cfgid[128];

		do {
			ret = sceCdOpenConfig(1, 0, CFGID_NBLOCKS, &stat);
		} while ((stat & CFG_RETRY_MASK) || ret == 0);
		do {
			ret = sceCdReadConfig(cfgid, &stat);
		} while ((stat & CFG_RETRY_MASK) || ret == 0);
		do {
			ret = sceCdCloseConfig(&stat);
		} while ((stat & CFG_RETRY_MASK) || ret == 0);
		memset(cfgid + CFGID_LEN, 0, sizeof(cfgid) - CFGID_LEN);
		des64_cbc_encrypt(CFGID_KEY, (u_long *)cfgid, CFGID_ENC_LEN, CFGID_IV);
		base64_encode(romosd_cfgid, cfgid, CFGID_ENC_LEN);
	}
	get_model();
	/* the list of modules of the system partition, decrypted */
	memset(modules_cnf, 0, sizeof(modules_cnf));
	fd = sceOpen("pfs0:/modules.cnf", SCE_RDONLY);
	if (fd >= 0) {
		len = sceRead(fd, modules_cnf, sizeof(modules_cnf) - 1);
		sceClose(fd);
		if (len < 0) {
			modules_cnf[0] = '\0';
		} else {
			des64_ecb_decrypt(MODCNF_KEY, (u_long *)modules_cnf, len);
			modules_cnf[len] = '\0';
		}
	}
	find_ps1drv();
	find_dvdplayer();
	return 0;
}

#define MODEL_READ_ERROR 0x80
#define MODEL_UNKNOWN   0x40
#define MODEL_LEN       16
#define OSDSYS_MODEL_OFFSET 0x8c808     /* of the model name in rom0:OSDSYS */

/* The model name: the oldest consoles have it in the OSD, the others in
   the drive controller. */
static int get_model(void)
{
	int fd;
	int ret;
	u_int stat;

	memset(romosd_model, 0, MODEL_LEN + 1);
	if (romosd_romver[ROMVER_REGION] == 'T') {
		strcpy(romosd_model, "DTL-T10000");
		return 0;
	}
	if (romosd_romver[0] == '0' && romosd_romver[1] == '1' && romosd_romver[2] == '0') {
		if (romosd_romver[3] == '0') {
			strcpy(romosd_model, "SCPH-10000");
			DPRINTF(("get_model: ROM %.4s, model %s\n", romosd_romver, romosd_model));
			return 0;
		}
		fd = sceOpen("rom0:OSDSYS", SCE_RDONLY);
		if (fd < 0) {
			strcpy(romosd_model, "Unknown");
			DPRINTF(("get_model: no rom0:OSDSYS (%d), model %s\n", fd, romosd_model));
			return 0;
		}
		sceLseek(fd, OSDSYS_MODEL_OFFSET, SCE_SEEK_SET);
		sceRead(fd, romosd_model, MODEL_LEN + 1);
		sceClose(fd);
		if (romosd_romver[ROMVER_TYPE] == 'D' && strcmp(romosd_model, "SCPH-10000") == 0) {
			strcpy(romosd_model, "DTL-H10000");
		}
		return 0;
	}
	ret = sceCdRM(romosd_model, &stat);
	romosd_model[MODEL_LEN] = '\0';
	if (ret != 1 || (stat & MODEL_READ_ERROR)) {
		return -SCE_EIO;
	}
	if ((stat & MODEL_UNKNOWN) || romosd_model[0] == '\0') {
		strcpy(romosd_model, "Unknown");
	}
	return 0;
}

#define TRIM_VERSION(ver)                       \
    {                                           \
        int i;                                  \
        for (i = 0; (ver)[i] != '\0'; i++) {    \
            if ((ver)[i] < ' ') {               \
                (ver)[i] = '\0';                \
                break;                          \
            }                                   \
        }                                       \
    }

/* The PS1 driver: the ROM one (rom0:PS1ID, rom0:PS1VER) and the one
   installed on the HDD. */
int find_ps1drv(void)
{
	char buf[16]; /* unused, but part of the layout */
	char dir[PROGRAM_PATH_SIZE];
	int major, minor;
	int hdd_major, hdd_minor;
	int fd;

	memset(ps1drv_rom_id, 0, sizeof(ps1drv_rom_id));
	memset(ps1drv_rom_ver, 0, sizeof(ps1drv_rom_ver));
	memset(ps1drv_hdd_id, 0, sizeof(ps1drv_hdd_id));
	memset(ps1drv_hdd_ver, 0, sizeof(ps1drv_hdd_ver));
	memset(ps1drv_path, 0, sizeof(ps1drv_path));
	major = minor = 0;
	fd = sceOpen("rom0:PS1ID", SCE_RDONLY);
	if (fd >= 0) {
		sceRead(fd, ps1drv_rom_id, sizeof(ps1drv_rom_id));
		sceClose(fd);
		if (parse_version(ps1drv_rom_id, &major, &minor, NULL) == 0) {
			fd = sceOpen("rom0:PS1VER", SCE_RDONLY);
			if (fd >= 0) {
				sceRead(fd, ps1drv_rom_ver, sizeof(ps1drv_rom_ver));
				sceClose(fd);
				ps1drv_rom_ver[sizeof(ps1drv_rom_ver) - 1] = '\0';
			}
		}
	} else if (romosd_romver[0] == '0' && romosd_romver[1] == '1') {
		/* consoles whose ROM has no PS1ID: the driver follows the ROM version */
		if (romosd_romver[2] == '0' && romosd_romver[ROMVER_REGION] == 'J') {
			major = 1;
			minor = 0;
			strcpy(ps1drv_rom_ver, "1.00");
		} else if (romosd_romver[2] == '1' && romosd_romver[ROMVER_REGION] == 'A') {
			major = 1;
			minor = 10;
			strcpy(ps1drv_rom_ver, "1.10");
		} else if (romosd_romver[ROMVER_REGION] == 'J') {
			major = 1;
			minor = 1;
			strcpy(ps1drv_rom_ver, "1.01");
		} else {
			major = 1;
			minor = 10;
			strcpy(ps1drv_rom_ver, "1.10");
		}
	}
	hdd_major = hdd_minor = 0;
	if (find_hdd_program("ps1drv", dir, ps1drv_hdd_id, ps1drv_hdd_ver, &hdd_major, &hdd_minor) == 1) {
		sprintf(ps1drv_path, "%sps1drv.elf", dir);
	}
	TRIM_VERSION(ps1drv_rom_ver);
	TRIM_VERSION(ps1drv_hdd_ver);
	return 0;
}

/* The DVD player: the ROM one (rom1:DVDID, rom1:DVDVER) and the one
   installed on the HDD. */
int find_dvdplayer(void)
{
	char dir[PROGRAM_PATH_SIZE];
	int major, minor;
	int hdd_major, hdd_minor;
	int fd;

	memset(dvdplayer_rom_id, 0, sizeof(dvdplayer_rom_id));
	memset(dvdplayer_rom_ver, 0, sizeof(dvdplayer_rom_ver));
	memset(dvdplayer_hdd_id, 0, sizeof(dvdplayer_hdd_id));
	memset(dvdplayer_hdd_ver, 0, sizeof(dvdplayer_hdd_ver));
	dvdplayer_region = -1;
	major = -1;
	minor = -1;
	hdd_major = -1;
	hdd_minor = -1;
	fd = sceOpen("rom1:DVDID", SCE_RDONLY);
	if (fd >= 0) {
		sceRead(fd, dvdplayer_rom_id, sizeof(dvdplayer_rom_id));
		sceClose(fd);
		if (parse_version(dvdplayer_rom_id, &major, &minor, &dvdplayer_region) == 0) {
			fd = sceOpen("rom1:DVDVER", SCE_RDONLY);
			if (fd >= 0) {
				sceRead(fd, dvdplayer_rom_ver, sizeof(dvdplayer_rom_ver));
				sceClose(fd);
				dvdplayer_rom_ver[sizeof(dvdplayer_rom_ver) - 1] = '\0';
			}
		}
	} else if (romosd_romver[0] == '0' && romosd_romver[1] == '1' && romosd_romver[2] == '0'
	    && (romosd_romver[3] == '0' || romosd_romver[3] == '1') && romosd_romver[ROMVER_REGION] == 'J') {
		/* Japanese 1.00 and 1.01 ROMs have no DVDID */
		dvdplayer_region = 'J';
	}
	if (find_hdd_program("dvdplayer", dir, dvdplayer_hdd_id, dvdplayer_hdd_ver, &hdd_major, &hdd_minor) == 1) {
		sprintf(dvdplayer_path, "%sdvdplayer.elf", dir);
	}
	TRIM_VERSION(dvdplayer_rom_ver);
	TRIM_VERSION(dvdplayer_hdd_ver);
	return 0;
}

int romosd_get_model(char *buf)
{
	if (buf == NULL) {
		return -SCE_EINVAL;
	}
	strcpy(buf, romosd_model);
	return 0;
}

int romosd_get_mvid(char *buf)
{
	if (buf == NULL) {
		return -SCE_EINVAL;
	}
	strcpy(buf, romosd_mvid);
	return 0;
}

int romosd_get_cfgid(char *buf)
{
	if (buf == NULL) {
		return -SCE_EINVAL;
	}
	strcpy(buf, romosd_cfgid);
	return 0;
}

int romosd_get_romid(char *buf)
{
	if (buf == NULL) {
		return -SCE_EINVAL;
	}
	strcpy(buf, romosd_romid);
	return 0;
}

int romosd_get_ps1drv_id(char *buf, int where)
{
	if (buf == NULL) {
		return -SCE_EINVAL;
	}
	switch (where) {
	case ROMOSD_ROM:
		strcpy(buf, ps1drv_rom_id);
		return 0;
	case ROMOSD_HDD:
		strcpy(buf, ps1drv_hdd_id);
		return 0;
	default:
		return -SCE_EINVAL;
	}
}

int romosd_get_ps1drv_ver(char *buf, int where)
{
	if (buf == NULL) {
		return -SCE_EINVAL;
	}
	switch (where) {
	case ROMOSD_ROM:
		strcpy(buf, ps1drv_rom_ver);
		return 0;
	case ROMOSD_HDD:
		strcpy(buf, ps1drv_hdd_ver);
		return 0;
	default:
		return -SCE_EINVAL;
	}
}

int romosd_get_ps1drv_path(char *buf)
{
	if (buf == NULL) {
		return -SCE_EINVAL;
	}
	strcpy(buf, ps1drv_path);
	return 0;
}

int romosd_get_dvdplayer_region(void)
{
	return dvdplayer_region;
}

int romosd_get_dvdplayer_id(char *buf, int where)
{
	if (buf == NULL) {
		return -SCE_EINVAL;
	}
	switch (where) {
	case ROMOSD_ROM:
		strcpy(buf, dvdplayer_rom_id);
		return 0;
	case ROMOSD_HDD:
		strcpy(buf, dvdplayer_hdd_id);
		return 0;
	default:
		return -SCE_EINVAL;
	}
}

int romosd_get_dvdplayer_ver(char *buf, int where)
{
	if (buf == NULL) {
		return -SCE_EINVAL;
	}
	switch (where) {
	case ROMOSD_ROM:
		strcpy(buf, dvdplayer_rom_ver);
		return 0;
	case ROMOSD_HDD:
		strcpy(buf, dvdplayer_hdd_ver);
		return 0;
	default:
		return -SCE_EINVAL;
	}
}

int romosd_get_dvdplayer_path(char *buf)
{
	if (buf == NULL) {
		return -SCE_EINVAL;
	}
	strcpy(buf, dvdplayer_path);
	return 0;
}

extern u_char launcher_start[];
extern u_char launcher_end[];

#define LAUNCHER_ADDR   ((void *)0x00100000)
/* the words the launcher reads as its options */
#define LAUNCHER_PARAMS ((int *)0x00200000)

/* Passes the arguments and browser options to the launcher. */
void romosd_exec(int argc, char **argv, int skip_mc, int skip_hdd, int skip_forbid)
{
	sceSifExitRpc();
	memcpy(LAUNCHER_ADDR, launcher_start, launcher_end - launcher_start);
	LAUNCHER_PARAMS[0] = skip_mc;
	LAUNCHER_PARAMS[1] = skip_hdd;
	LAUNCHER_PARAMS[2] = skip_forbid;
	FlushCache(WRITEBACK_DCACHE);
	FlushCache(INVALIDATE_ICACHE);
	ExecPS2(LAUNCHER_ADDR, NULL, argc, argv);
}

static const char romosd_version[] = "PsIIromosd  ...."; /* unused, but part of the layout */
