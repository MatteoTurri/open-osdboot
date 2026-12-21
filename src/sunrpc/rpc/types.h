/*
 * The part of Sun RPC's <rpc/types.h> the XDR routines use, for the EE:
 * there is no <sys/types.h>, <features.h> or <netinet/in.h> here, so the
 * types and macros they would give are defined directly. long is 64 bits.
 */
#ifndef _RPC_TYPES_H
#define _RPC_TYPES_H 1

#define __BEGIN_DECLS
#define __END_DECLS
#define __THROW

typedef int bool_t;
typedef int enum_t;

#ifndef FALSE
#      define  FALSE   (0)
#endif
#ifndef TRUE
#      define  TRUE    (1)
#endif
#ifndef NULL
#      define  NULL 0
#endif

#include <stdlib.h>		/* For malloc decl.  */
#define mem_alloc(bsize)	malloc(bsize)
#define mem_free(ptr, bsize)	free(ptr)

typedef unsigned char u_char;
typedef unsigned short u_short;
typedef unsigned int u_int;
typedef unsigned long u_long;
typedef long long quad_t;
typedef unsigned long long u_quad_t;
typedef char *caddr_t;

typedef signed char int8_t;
typedef unsigned char uint8_t;
typedef short int16_t;
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned int uint32_t;
typedef long long int64_t;
typedef unsigned long long uint64_t;
typedef unsigned int u_int32_t;

#endif /* rpc/types.h */
