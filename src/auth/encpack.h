#ifndef ENCPACK_H
#define ENCPACK_H

/*
 * Encrypted package: an XDR header, an XDR checksum block and the payload
 * encrypted with XXTEA.
 */

#include <rpc/rpc.h>

typedef char *encpack_string;

struct encpack_header {
	int size;                   /* byte offset of the checksum block */
	int packsize;               /* encrypted payload size in bytes */
	char *name;
	char *strversion;
	int majorversion;
	int minorversion;
	char *distarea;
	u_long timestamp;
	char *date;
	char *time;
};

struct encpack_exheader {
	int version;
	union {
		encpack_string v1;
	} u;
};

struct encpack_cksum {
	int headersize;             /* size of this checksum block in bytes */
	int headercksum;
	int packcksum;
};

/* encpack.error */
#define ENCPACK_ERR_DECODE  1   /* the headers cannot be decoded */
#define ENCPACK_ERR_CKSUM   2   /* of the headers */
#define ENCPACK_ERR_DECRYPT 3   /* payload validation failed before or after decryption */

/* encpack.flags: the headers decoded, to be freed */
#define ENCPACK_HAVE_HEADER     0x1
#define ENCPACK_HAVE_EXHEADER   0x2

#define ENCPACK_EXHEADER_V1 1   /* the version of the extended header known */

struct encpack {
	int error;                  /* ENCPACK_ERR_*, 0 if none */
	int flags;                  /* ENCPACK_HAVE_* */
	int unused_08;              /* unused, but part of the layout */
	int unused_0C;              /* unused, but part of the layout */
	struct encpack_header header;
	struct encpack_exheader exheader;
	int (*log)(const char *fmt, ...);
	int packoffset;             /* byte offset from the start of the package */
	int packsize;
	u_int packcksum;
	char *pool_base;
	char *pool_cur;
	int pool_size;
	char *name;
	char *strversion;
	int majorversion;
	int minorversion;
	char *distarea;
	u_long timestamp;
	char *date;
	char *time;
};

#define CRC_TABLE_SIZE  256

struct crc {
	u_int crc;
	u_int table[CRC_TABLE_SIZE];
	int len;                    /* of the data so far, added in at the end */
};

bool_t xdr_encpack_string(XDR *xdrs, encpack_string *objp);
bool_t xdr_encpack_exheader(XDR *xdrs, struct encpack_exheader *objp);
bool_t xdr_encpack_header(XDR *xdrs, struct encpack_header *objp);
bool_t xdr_encpack_cksum(XDR *xdrs, struct encpack_cksum *objp);

u_int crc_size(unsigned char *buf, int size);
void crc_init(struct crc *c);
void crc_update(struct crc *c, unsigned char *buf, int len);
u_int crc_final(struct crc *c);

int btea(u_int *v, int n, u_int *k);

char *encpack_strdup(struct encpack *pack, char *s);
struct encpack *encpack_create(const char *name, void *buf, int size, int (*log)(const char *fmt, ...));
void encpack_destroy(struct encpack *pack);
int encpack_decrypt(struct encpack *pack, void *buf, int size);
void encpack_print(struct encpack *pack, int (*print)(const char *fmt, ...));

#endif /* ENCPACK_H */
