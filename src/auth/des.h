#ifndef DES_H
#define DES_H

/*
 * CBC contexts carry the chaining value between calls. Lengths count
 * whole blocks. Single DES requires at least one block per call.
 */

#include <eetypes.h>
#include <des_blocks.h>

struct des_ctx;
struct des3_ctx;

int des_enc_open(u_char *key, u_char *iv, struct des_ctx **ctxp);
int des_enc(struct des_ctx *ctx, u_char *in, u_char *out, u_int n);
int des_enc_inplace(struct des_ctx *ctx, u_char *buf, u_int n);
int des_enc_close(struct des_ctx *ctx);

int des_dec_open(u_char *key, u_char *iv, struct des_ctx **ctxp);
int des_dec(struct des_ctx *ctx, u_char *in, u_char *out, u_int n);
int des_dec_inplace(struct des_ctx *ctx, u_char *buf, u_int n);
int des_dec_close(struct des_ctx *ctx);

int des3_enc_open(u_char *key1, u_char *key2, u_char *key3, u_char *iv, struct des3_ctx **ctxp);
int des3_enc(struct des3_ctx *ctx, u_char *in, u_char *out, u_int n);
int des3_enc_inplace(struct des3_ctx *ctx, u_char *buf, u_int n);
int des3_enc_close(struct des3_ctx *ctx);

int des3_dec_open(u_char *key1, u_char *key2, u_char *key3, u_char *iv, struct des3_ctx **ctxp);
int des3_dec(struct des3_ctx *ctx, u_char *in, u_char *out, u_int n);
int des3_dec_inplace(struct des3_ctx *ctx, u_char *buf, u_int n);
int des3_dec_close(struct des3_ctx *ctx);

#endif /* DES_H */
