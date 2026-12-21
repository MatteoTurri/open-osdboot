/*
 * The configuration files, read through a small buffered reader: p2lboot.cnf
 * from every device and the entries it holds, and p2lboot.opt and the
 * p2lboot.sig signature on the memory card.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include "osd.h"
#include "dbg.h"
#include "cnf.h"
#include "ui/msg.h"

#ifdef CNF_DEBUG
#define DPRINTF(args)   dbg_printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

#define POOL_SIZE       0x2000
#define POOL_ALIGN      4

/* Read limit for p2lboot.sig, shorter than boot_param.sig. */
#define SIG_READ_MAX    0x45

/* Strings and entries grow up from the base. The table of pointers to
   entries grows down from the top, in reverse order of insertion. */
struct pool {
	char buf[POOL_SIZE];
	char *lo;
	char *hi;
	int lineno;         /* counted but never reported */
	int nentries;
	int overflows;      /* the allocations that did not fit */
};

/* Appends c to the word being read into the pool. */
#define POOL_PUTC(c)                    \
    if (p < cnf_pool->hi)               \
        *p++ = (c);                     \
    else {                              \
        cnf_pool->overflows++;          \
        return NULL;                    \
    }

static unsigned char cnf_buf[0x1000];
static int cnf_read_errors;
static struct pool cnf_pool1, cnf_pool2;

unsigned char *cnf_pos = cnf_buf;
int cnf_left = 0;
/* The current and previous sets of entries across all devices. */
struct pool *cnf_pool = &cnf_pool1;
struct pool *cnf_pool_old = &cnf_pool2;
int cnf_pool_ready = 0;

static int cnf_getc(FIO *fp)
{
	if (cnf_left <= 0) {
		cnf_left = fio_read(fp, cnf_buf, sizeof(cnf_buf));
		if (cnf_left == 0) {
			return -1;
		}
		if (cnf_left < 0) {
			cnf_read_errors++;
			return cnf_left;
		}
		cnf_pos = cnf_buf;
	}
	cnf_left--;
	return *cnf_pos++;
}

static void cnf_ungetc(FIO *fp, int c)
{
	cnf_left++;
	*--cnf_pos = c;
}

static void cnf_rewind(void)
{
	cnf_pos = cnf_buf;
	cnf_left = 0;
}

/* Discards excess characters. A full buffer has no terminating NUL. */
static int cnf_gets(FIO *fp, char *buf, int size)
{
	char *p;
	int c;

	DPRINTF(("cnf_gets\n"));
	p = buf;
	while ((c = cnf_getc(fp)) != -1) {
		if (c < 0) {
			return c;
		}
		if (c == '\n') {
			break;
		}
		if (size-- > 0) {
			*p++ = c;
		}
	}
	if (size > 0) {
		*p = '\0';
	}
	return p - buf;
}

/* Reads the user options from OPT_PATH over the defaults. */
int opt_load(struct boot_param *bp)
{
	FIO *fp;
	int ret;

	opt_default(bp);
	fp = fio_fopen(OPT_PATH, "r");
	if (fp == NULL) {
		if (bp->error >= BOOT_ERR_NONE) {
			bp->error = BOOT_ERR_WARN;
			msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_PREF_OPEN);
		}
		return -1;
	}
	ret = opt_parse(bp, cnf_gets, fp);
	cnf_rewind();
	fio_close(fp);
	return ret;
}

static char *pool_alloc(struct pool *pool, int size, int align)
{
	char *p;

	DPRINTF(("pool_alloc %d\n", size));
	p = (char *)(((int)pool->lo + align - 1) / align * align);
	if (p + size <= pool->hi) {
		pool->lo = p + size;
		return p;
	}
	pool->overflows++;
	return NULL;
}

static char *pool_strdup(struct pool *pool, const char *s)
{
	char *p;

	if (s == NULL) {
		return NULL;
	}
	if (*s == '\0') {
		return "";
	}
	p = pool_alloc(pool, strlen(s) + 1, POOL_ALIGN);
	if (p != NULL) {
		strcpy(p, s);
	}
	return p;
}

static char *pool_alloc_top(struct pool *pool, int size, int align)
{
	char *p;

	DPRINTF(("pool_alloc_top %d\n", size));
	p = (char *)(((int)pool->hi - size) / align * align);
	if (p >= pool->lo) {
		pool->hi = p;
		return p;
	}
	pool->overflows++;
	return NULL;
}

/* Reads a word or, with rest set, the remaining text up to a comment or
   newline. Backslash escapes the next character or joins lines. Returns
   "" at a line boundary and NULL on EOF before a word or pool overflow. */
static char *cnf_token(struct boot_param *bp, FIO *fp, int rest)
{
	char *p = cnf_pool->lo;
	int quoted;
	int c;
	char *s;

	DPRINTF(("cnf_token\n"));
	quoted = 0;
	for (;;) {
		do {
			c = cnf_getc(fp);
			if (c < 0) {
				return NULL;
			}
		} while (isspace(c) && c != '\n');
		if (c == '\n' || c == '#') {
			cnf_ungetc(fp, c);
			return "";
		}
		if (c == '"') {
			quoted = 1;
			break;
		}
		if (c == '\\') {
			c = cnf_getc(fp);
			if (c < 0) {
				return NULL;
			}
		}
		if (c == '\n') {
			cnf_pool->lineno++;
			continue;
		}
		POOL_PUTC(c);
		break;
	}
	for (;;) {
		c = cnf_getc(fp);
		if (c < 0) {
			goto end;
		}
		if ((!rest && !quoted && isspace(c)) || c == '\n' || (!quoted && c == '#') || (!rest && c == '"')) {
			if (c == '\n' || c == '#' || (!quoted && c == '"')) {
				cnf_ungetc(fp, c);
			}
			goto end;
		}
		if (c == '\\') {
			c = cnf_getc(fp);
			if (c < 0) {
				goto end;
			}
		}
		if (c == '\n') {
			cnf_pool->lineno++;
			continue;
		}
		POOL_PUTC(c);
	}
end:
	POOL_PUTC('\0');
	s = cnf_pool->lo;
	cnf_pool->lo = p;
	return s;
}

static int cnf_skipline(struct boot_param *bp, FIO *fp)
{
	int c;

	DPRINTF(("cnf_skipline\n"));
	do {
		c = cnf_getc(fp);
		if (c < 0) {
			return c;
		}
	} while (c != '\n');
	cnf_pool->lineno++;
	return 0;
}

/* Reads the entries of p2lboot.cnf on dev. */
int cnf_load(struct boot_param *bp, int dev)
{
	struct cnf_entry e;
	char path[BOOT_PATH_SIZE];
	struct cnf_entry *ep, **slot;
	FIO *fp;
	char *s;

	DPRINTF(("cnf_load\n"));
	if ((dev & FIO_DEVMASK) == FIO_MC) {
		fio_makepath(path, sizeof(path), CNF_DIR "/p2lboot.cnf", dev);
	} else {
		fio_makepath(path, sizeof(path), "p2lboot.cnf", dev);
	}
	fp = fio_fopen(path, "r");
	if (fp == NULL) {
		return -1;
	}
	cnf_pool->lineno = 1;
	cnf_read_errors = 0;
	cnf_pool->overflows = 0;
	for (;;) {
		s = cnf_token(bp, fp, 0);
		if (s == NULL) {
			goto done;
		}
		if (*s == '\0') {
			if (cnf_skipline(bp, fp) < 0) {
				goto done;
			}
			continue;
		}
		memset(&e, 0, sizeof(e));
		e.name = s;
		s = cnf_token(bp, fp, 0);
		e.dev = dev;
		if (s == NULL) {
			s = "";
		}
		e.kernel = s;
		fio_parsedev(e.kernel, &e.kernel, &e.kernel_dev, dev);
		if ((e.kernel_dev & FIO_DEVMASK) == FIO_MC) {
			s = pool_alloc(cnf_pool, strlen(e.kernel) + sizeof(CNF_DIR "/"), 1);
			if (s == NULL) {
				goto done;
			}
			sprintf(s, "%s/%s", CNF_DIR, e.kernel);
			e.kernel = s;
		}
		s = cnf_token(bp, fp, 0);
		if (s == NULL) {
			s = "";
		}
		e.ramdisk = s;
		if (*s == '\0' || strcmp(s, "-") == 0) {
			e.ramdisk_dev = 0;
		} else {
			fio_parsedev(e.ramdisk, &e.ramdisk, &e.ramdisk_dev, dev);
			if ((e.ramdisk_dev & FIO_DEVMASK) == FIO_MC) {
				s = pool_alloc(cnf_pool, strlen(e.ramdisk) + sizeof(CNF_DIR "/"), 1);
				if (s == NULL) {
					goto done;
				}
				sprintf(s, "%s/%s", CNF_DIR, e.ramdisk);
				e.ramdisk = s;
			}
		}
		e.opt[CNF_OPT_IMAGESET] = cnf_token(bp, fp, 0);
		if (e.opt[CNF_OPT_IMAGESET] == NULL) {
			e.opt[CNF_OPT_IMAGESET] = "";
		}
		e.opt[CNF_OPT_ROOT] = cnf_token(bp, fp, 0);
		if (e.opt[CNF_OPT_ROOT] == NULL) {
			e.opt[CNF_OPT_ROOT] = "";
		}
		e.opt[CNF_OPT_ARGS] = cnf_token(bp, fp, 0);
		if (e.opt[CNF_OPT_ARGS] == NULL) {
			e.opt[CNF_OPT_ARGS] = "";
		}
		e.rest = cnf_token(bp, fp, 1);
		if (e.rest == NULL) {
			e.rest = "";
		}
		ep = (struct cnf_entry *)pool_alloc(cnf_pool, sizeof(*ep), POOL_ALIGN);
		slot = (struct cnf_entry **)pool_alloc_top(cnf_pool, sizeof(*slot), POOL_ALIGN);
		if (ep == NULL || slot == NULL) {
			goto done;
		}
		cnf_pool->nentries++;
		*slot = ep;
		*ep = e;
		if (cnf_skipline(bp, fp) < 0) {
			goto done;
		}
	}
done:
	if (cnf_read_errors != 0 && bp->error >= BOOT_ERR_WARN) {
		bp->error = BOOT_ERR_FAIL;
		msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_FILE_IO, path);
	}
	if (cnf_pool->overflows != 0 && bp->error >= BOOT_ERR_NONE) {
		bp->error = BOOT_ERR_WARN;
		msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_TOO_MANY_ENTRIES);
	}
	cnf_rewind();
	fio_close(fp);
	return 0;
}

/* Copies the entries of an unchanged device from the previous pool. */
int cnf_copy(struct boot_param *bp, int dev)
{
	struct cnf_entry **tab, *ep, **slot;
	int i;

	DPRINTF(("cnf_copy\n"));
	tab = (struct cnf_entry **)(cnf_pool_old->buf + POOL_SIZE);
	tab -= cnf_pool_old->nentries;
	for (i = 0; i < cnf_pool_old->nentries; i++) {
		if (tab[i]->dev != dev) {
			continue;
		}
		ep = (struct cnf_entry *)pool_alloc(cnf_pool, sizeof(*ep), POOL_ALIGN);
		slot = (struct cnf_entry **)pool_alloc_top(cnf_pool, sizeof(*slot), POOL_ALIGN);
		if (ep == NULL || slot == NULL) {
			if (bp->error >= BOOT_ERR_NONE) {
				bp->error = BOOT_ERR_WARN;
				msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_TOO_MANY_ENTRIES);
			}
			return 0;
		}
		*ep = *tab[i];
		ep->name = pool_strdup(cnf_pool, tab[i]->name);
		ep->kernel = pool_strdup(cnf_pool, tab[i]->kernel);
		ep->ramdisk = pool_strdup(cnf_pool, tab[i]->ramdisk);
		ep->opt[CNF_OPT_IMAGESET] = pool_strdup(cnf_pool, tab[i]->opt[CNF_OPT_IMAGESET]);
		ep->opt[CNF_OPT_ROOT] = pool_strdup(cnf_pool, tab[i]->opt[CNF_OPT_ROOT]);
		ep->opt[CNF_OPT_ARGS] = pool_strdup(cnf_pool, tab[i]->opt[CNF_OPT_ARGS]);
		ep->rest = pool_strdup(cnf_pool, tab[i]->rest);
		if (cnf_pool->overflows != 0) {
			if (bp->error >= BOOT_ERR_NONE) {
				bp->error = BOOT_ERR_WARN;
				msg_format(bp->msg, sizeof(bp->msg), bp->lang, TXT_TOO_MANY_ENTRIES);
			}
			return 0;
		}
		cnf_pool->nentries++;
		*slot = ep;
	}
	return 0;
}

void cnf_print(struct cnf_entry *e)
{
	char buf[BOOT_PATH_SIZE];

	DPRINTF(("cnf_print\n"));
	fio_makepath(buf, sizeof(buf), e->name, e->dev);
	dbg_printf("%s ", buf);
	fio_makepath(buf, sizeof(buf), e->kernel, e->kernel_dev);
	dbg_printf("%s ", buf);
	if (e->ramdisk_dev != 0) {
		fio_makepath(buf, sizeof(buf), e->ramdisk, e->ramdisk_dev);
		dbg_printf("%s ", buf);
	} else {
		dbg_printf("- ");
	}
	dbg_printf("%s %s '%s' '%s'\n", e->opt[CNF_OPT_IMAGESET], e->opt[CNF_OPT_ROOT], e->opt[CNF_OPT_ARGS], e->rest);
}

/* Writes "dev%name%kernel%ramdisk" for e into sig, the device in hex. */
void cnf_entry_sig(struct cnf_entry *e, char *sig, int size)
{
	char buf[BOOT_PATH_SIZE];
	char *p;
	const char *s;

	if (size <= 0) {
		return;
	}
	p = sig;
	sprintf(buf, "%x%%", e->dev);
	for (s = buf; *s != '\0' && --size > 1;) {
		*p++ = *s++;
	}
	for (s = e->name; *s != '\0' && --size > 1;) {
		*p++ = *s++;
	}
	if (--size > 1) {
		*p++ = '%';
	}
	if (e->dev != e->kernel_dev) {
		fio_makepath(buf, sizeof(buf), e->kernel, e->kernel_dev);
		s = buf;
	} else {
		s = e->kernel;
	}
	for (; *s != '\0' && --size > 1;) {
		*p++ = *s++;
	}
	if (--size > 1) {
		*p++ = '%';
	}
	if (e->ramdisk_dev != 0) {
		if (e->dev != e->ramdisk_dev) {
			fio_makepath(buf, sizeof(buf), e->ramdisk, e->ramdisk_dev);
			s = buf;
		} else {
			s = e->ramdisk;
		}
		for (; *s != '\0' && --size > 1;) {
			*p++ = *s++;
		}
	}
	*p = '\0';
}

/* Parses a hexadecimal value followed by a percent sign; 0 if s is not one. */
static int cnf_percent(const char *s)   /* unused, but part of the layout */
{
	char *end;
	int v;

	v = strtol(s, &end, 16);
	if (s == end || *end != '%') {
		v = 0;
	}
	return v;
}

/* Writes the signature of the chosen entry to SIG_PATH. */
int sig_save(struct boot_param *bp)
{
	char *sig = bp->sig;
	FIO *fp;

	fp = fio_fopen(SIG_PATH, "w");
	if (fp == NULL) {
		return -1;
	}
	fio_write(fp, sig, strlen(sig) + 1);
	fio_close(fp);
	return 0;
}

/* Reads the signature of the entry chosen last from SIG_PATH. */
int sig_load(struct boot_param *bp)
{
	FIO *fp;
	int n;

	DPRINTF(("sig_load\n"));
	strcpy(bp->sig, "");
	fp = fio_fopen(SIG_PATH, "r");
	if (fp == NULL) {
		return -1;
	}
	n = fio_read(fp, bp->sig, SIG_READ_MAX);
	if (n < 0) {
		return -1;      /* NOTE: bug: fp is left open */
	}
	bp->sig[n] = '\0';
	fio_close(fp);
	return 0;
}

/* Returns the combined table for all devices in the current pool. */
void cnf_entries(struct cnf_entry ***tab, int *count)
{
	struct pool *pool = cnf_pool;
	struct cnf_entry **end = (struct cnf_entry **)(pool->buf + POOL_SIZE);
	int n = pool->nentries;

	*count = n;
	*tab = end - n;
}

static inline void pool_init(struct pool *pool)
{
	pool->lo = pool->buf;
	pool->hi = pool->buf + POOL_SIZE;
	pool->nentries = 0;
	pool->overflows = 0;
}

/* Keeps the old entries available to cnf_copy while rebuilding the table. */
void cnf_pool_swap(void)
{
	struct pool *p;

	if (!cnf_pool_ready) {
		cnf_pool_ready = 1;
		pool_init(cnf_pool);
	}
	p = cnf_pool;
	cnf_pool = cnf_pool_old;
	cnf_pool_old = p;
	DPRINTF(("cnf_pool_swap: pool %p, old %p\n", cnf_pool, cnf_pool_old));
	pool_init(cnf_pool);
}
