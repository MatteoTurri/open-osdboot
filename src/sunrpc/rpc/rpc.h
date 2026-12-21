/*
 * What the XDR routines take from Sun RPC's <rpc/rpc.h>: the types, the XDR
 * interface and the byte order conversions. The EE is little endian.
 */
#ifndef _RPC_RPC_H
#define _RPC_RPC_H 1

#include <rpc/types.h>
#include <rpc/xdr.h>

#define ntohl(x) \
    ((((x) & 0xff000000) >> 24) | (((x) & 0x00ff0000) >> 8) | \
     (((x) & 0x0000ff00) << 8) | (((x) & 0x000000ff) << 24))
#define htonl(x) ntohl(x)

extern void bcopy(const void *src, void *dst, unsigned int len);

#endif /* rpc/rpc.h */
