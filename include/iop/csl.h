/* csl: the buffers through which the modules of the Component Sound Library
   (MODMIDI, MODHSYN) are connected. */

#ifndef IOP_CSL_H
#define IOP_CSL_H

typedef struct {
	int sema;
	void *buff;
} sceCslBuffCtx;

typedef struct {
	int buffNum;
	sceCslBuffCtx *buffCtx;
} sceCslBuffGrp;

typedef struct {
	int buffGrpNum;
	sceCslBuffGrp *buffGrp;
	void *conf;
	void *callBack;
	char **extmod;
} sceCslCtx;

/* Sequence and bank chunks share a creator ID and a four-byte type. */
#define SCEI_CHUNK_IS(chunk, name) match_chunk((chunk)->Creator, (chunk)->Type, "SCEI", name)

#define sceCslNoError   0
#define sceCslError     (-1)

#endif
