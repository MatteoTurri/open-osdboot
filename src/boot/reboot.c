/*
 * The reboot of the IOP with a module image held in EE memory: the IOP's
 * module loader is taught to load from a buffer, through a stub sent to it.
 */

#include <stddef.h>
#include <string.h>
#include <eekernel.h>
#include <sifcmd.h>
#include <sifrpc.h>
#include <sifdev.h>
#include "cpu.h"
#include "reboot.h"

#define LOADFILE_RPC    0x80000006

/* LOADFILE RPC functions */
#define LF_MODULE_LOAD  0
#define LF_BUFFER_LOAD  6

#define LF_PATH_MAX     252
#define LF_ARG_MAX      252

#define PACKET_F_ALLOC  0x01    /* rec_id of a SIF RPC packet */

/* the busy wait between the tries to bind the LOADFILE server */
#define LF_BIND_DELAY   0x100000

/* The reply overwrites the start of the request, one word for a path and two for a buffer. */
struct lf_module_load_arg {
	union {
		int arg_len;
		int result;
	} p;
	int unused_04; /* unused, but part of the layout */
	char path[LF_PATH_MAX];
	char args[LF_ARG_MAX];
};

struct lf_buffer_load_arg {
	union {
		void *addr;
		int result;
	} p;
	int arg_len;
	char unused_08[LF_PATH_MAX]; /* unused, but part of the layout */
	char args[LF_ARG_MAX];
};

static u_char iop_patch_buf[EE_QUADWORD_SIZE] __attribute__((aligned(EE_CACHE_LINE_SIZE)));
static sceSifClientData lf_client;
static union {
	struct lf_module_load_arg module;
	struct lf_buffer_load_arg buffer;
} lf_arg __attribute__((aligned(EE_CACHE_LINE_SIZE)));
static char *iop_mem;                   /* copy of the IOP memory */

/* the buffer load iop_patch adds to LOADFILE (lbbyee.s), relocated by hand */
extern u_int lbbyee_stub[0x20];
#define LBBYEE_DATA     0x60    /* the offset of its data */

static int lf_bind(void);
static void lf_unbind(void);
static int iop_patch(void);
static int iop_read(u_int addr, u_int *data);
static int iop_write(u_int addr, u_int data);
static int lf_module_load(const char *path, int arglen, const char *args, int mode);
static int lf_buffer_load(void *addr, int arglen, const char *args, int mode);

int iop_reboot(void *image, int size, int arglen, const char *args)
{
	sceSifDmaData dma;
	void *addr;

	sceSifInitRpc(0);
	sceSifExitRpc();
	sceSifResetIop("", 0);
	while (!sceSifSyncIop())
		;
	lf_bind();
	sceSifInitIopHeap();
	addr = sceSifAllocIopHeap(size);
	if (addr == NULL) {
		return -1;
	}
	dma.data = (u_int)image;
	dma.size = size;
	dma.addr = (u_int)addr;
	dma.mode = 0;
	sceSifSetDma(&dma, 1);
	iop_patch();
	lf_module_load("rom0:SYSCLIB", 0, NULL, 0);
	lf_buffer_load(addr, arglen, args, SIF_RPCM_NOWAIT);
	lf_unbind();
	/* clear the SIF initialization flags for the next boot */
	sceSifSetReg(SIF_SMFLG, SIF_STAT_SIFINIT);
	sceSifSetReg(SIF_SMFLG, SIF_STAT_CMDINIT);
	sceSifSetReg(SIF_SMFLG, SIF_STAT_BOOTEND);
	sceSifSetReg(SIF_SYSREG_RPCINIT, 0);
	sceSifSetReg(SIF_SYSREG_SUBADDR, 0);
	return 0;
}

static int lf_bind(void)
{
	int i;

	sceSifInitRpc(0);
	while (1) {
		if (sceSifBindRpc(&lf_client, LOADFILE_RPC, 0) < 0) {
			return 1;
		}
		if (lf_client.serve != NULL) {
			break;
		}
		i = LF_BIND_DELAY;
		while (i--)
			;
	}
	return 0;
}

/* Releases the packet without waiting for a reply from the restarting IOP. */
static void lf_unbind(void)
{
	sceSifRpcPkt *pkt = lf_client.rpcd.paddr;

	pkt->rpc_id = 0;
	pkt->rec_id &= ~PACKET_F_ALLOC;
}

/* where iop_patch copies the start of the IOP memory to, and how much */
#define IOP_MEM_COPY            ((char *)0x01e00000)
#define IOP_MEM_COPY_SIZE       0x80000

#define IMM_MASK        0xffff
#define JAL(addr)       (0x0c000000 | (((addr) >> 2) & 0x3ffffff))
#define LUI_S1(imm)     (0x3c110000 | (imm))
#define ORI_S1(imm)     (0x36310000 | (imm))
#define SLTIU_V0_A0(imm) (0x2c820000 | (imm))
#define LUI_V0(imm)     (0x3c020000 | (imm))
#define ADDIU_V0_V0(imm) (0x24420000 | (imm))
#define ADDIU_SP_SP(imm) (0x27bd0000 | ((imm) & IMM_MASK))
#define BNEZ_V0(off)    (0x14400000 | (off))
#define SW_RA_SP(off)   (0xafbf0000 | (off))
#define MOVE_V0_ZERO    0x00001021
#define SLL_V0_A0(sa)   (0x00041000 | (sa) << 6)
#define OPCODE_MASK     0xffff0000      /* of an instruction with an immediate */

/* the IOP's list of modules: a link word at IOP_MODULE_LIST, then the
   entries, linked by their first word */
#define IOP_MODULE_LIST 0x800
#define MODINFO_NAME    0x04
#define MODINFO_TEXT    0x18
#define MODINFO_TEXT_SIZE 0x1c

/* the export table of a library: its functions, from EXPORT_FUNCS */
#define EXPORT_FUNCS    0x14
#define LOADCORE_SCAN_SIZE 0x200
#define LOADCORE_LIBLIST 3      /* returns the list of the libraries */
#define MODLOAD_START_MODULE 8
#define MODLOAD_LOAD_BUFFER 10

/* Teaches the LOADFILE server a buffer load: its dispatcher accepts one
   more function, which runs our stub on the IOP. */
static int iop_patch(void)
{
	sceSifReceiveData rd;
	sceSifDmaData dma;
	u_int load_buffer, start_module;
	u_int dispatch_check, dispatch_entry;
	void *stub;
	u_int *code;

	iop_mem = IOP_MEM_COPY;
	SyncDCache(IOP_MEM_COPY, IOP_MEM_COPY + IOP_MEM_COPY_SIZE);
	if (sceSifGetOtherData(&rd, 0, iop_mem, IOP_MEM_COPY_SIZE, 0) < 0) {
		return 1;
	}
	load_buffer = 0;
	start_module = 0;
	dispatch_check = 0;
	dispatch_entry = 0;
	iop_find_modload(&load_buffer, &start_module);
	iop_find_loadfile(&dispatch_check, &dispatch_entry);
	if (load_buffer == 0 || start_module == 0 || dispatch_check == 0 || dispatch_entry == 0) {
		return 1;
	}
	sceSifInitIopHeap();
	stub = sceSifAllocIopHeap(sizeof(lbbyee_stub));
	/* fix up the two calls and the pointer to the stub's own data */
	code = &lbbyee_stub[5];
	code[0] = JAL(load_buffer);
	code[2] = LUI_S1(((u_int)stub + LBBYEE_DATA) >> 16);
	code[4] = ORI_S1(((u_int)stub + LBBYEE_DATA) & IMM_MASK);
	code[10] = JAL(start_module);
	/* the words written are all in its first 64 bytes */
	SyncDCache(lbbyee_stub, (char *)lbbyee_stub + EE_CACHE_LINE_SIZE - 1);
	dma.data = (u_int)lbbyee_stub;
	dma.addr = (u_int)stub;
	dma.size = sizeof(lbbyee_stub);
	dma.mode = 0;
	DI();
	sceSifSetDma(&dma, 1);
	EI();
	iop_write(dispatch_entry, (u_int)stub);
	iop_write(dispatch_check, SLTIU_V0_A0(LF_BUFFER_LOAD + 1));
	return 0;
}

/* Finds two of modload's exports, through loadcore's list of libraries. */
void iop_find_modload(u_int *load_buffer, u_int *start_module)
{
	u_int loadcore, text, size;
	u_int lui, addiu;
	u_int lib;
	u_int fn;
	u_char *p;
	u_char *lp;
	int i;

	if (iop_read(IOP_MODULE_LIST, &loadcore) < 0) {
		return;
	}
	if (iop_read(loadcore + MODINFO_TEXT, &text) < 0) {
		return;
	}
	if (iop_read(loadcore + MODINFO_TEXT_SIZE, &size) < 0) {
		return;
	}
	/* loadcore export table at the end of the text: link 0x830, version 1.1 and name */
	p = (u_char *)iop_mem + (text + size) - LOADCORE_SCAN_SIZE;
	for (i = LOADCORE_SCAN_SIZE - EXPORT_FUNCS - (LOADCORE_LIBLIST + 1) * 4; i >= 0; i -= 4) {
		if (p[i] == 0x30 && p[i + 1] == 0x08 && p[i + 2] == 0 && p[i + 3] == 0 && p[i + 8] == 1 && p[i + 9] == 1
		    && p[i + 12] == 'l' && p[i + 13] == 'o' && p[i + 14] == 'a' && p[i + 15] == 'd' && p[i + 16] == 'c'
		    && p[i + 17] == 'o' && p[i + 18] == 'r' && p[i + 19] == 'e') {
			break;
		}
	}
	if (i < 0) {
		return;
	}
	/* the export that returns the list: lui v0 and addiu v0 load its head */
	fn = *(u_int *)(p + i + EXPORT_FUNCS + LOADCORE_LIBLIST * 4);
	if (iop_read(fn, &lui) < 0) {
		return;
	}
	if ((lui & OPCODE_MASK) != LUI_V0(0)) {
		return;
	}
	if (iop_read(fn + 4, &addiu) < 0) {
		return;
	}
	if ((addiu & OPCODE_MASK) != ADDIU_V0_V0(0)) {
		return;
	}
	if (iop_read((lui << 16) + ((int)(addiu << 16) >> 16), &lib) < 0) {
		return;
	}
	while (lib != 0) {
		lp = (u_char *)iop_mem + lib;
		if (lp[12] == 'm' && lp[13] == 'o' && lp[14] == 'd' && lp[15] == 'l' && lp[16] == 'o' && lp[17] == 'a'
		    && lp[18] == 'd' && lp[19] == '\0') {
			if (load_buffer != NULL) {
				*load_buffer = *(u_int *)(lp + EXPORT_FUNCS + MODLOAD_LOAD_BUFFER * 4);
			}
			if (start_module != NULL) {
				*start_module = *(u_int *)(lp + EXPORT_FUNCS + MODLOAD_START_MODULE * 4);
			}
			return;
		}
		lib = *(u_int *)lp;
	}
}

/* Finds the LOADFILE server's dispatcher, the function number check and
   the jump table. */
void iop_find_loadfile(u_int *check, u_int *entry)
{
	u_int mod, name;
	u_int text, end;
	u_int *w;
	int i;

	mod = IOP_MODULE_LIST;
	while (mod != 0) {
		if (iop_read(mod + MODINFO_NAME, &name) < 0) {
			return;
		}
		if (name != 0 && strcmp(iop_mem + name, "LoadModuleByEE") == 0) {
			break;
		}
		if (iop_read(mod, &mod) < 0) {
			return;
		}
	}
	if (mod == 0) {
		return;
	}
	if (iop_read(mod + MODINFO_TEXT, &text) < 0) {
		return;
	}
	if (iop_read(mod + MODINFO_TEXT_SIZE, &end) < 0) {
		return;
	}
	end = text + end;
	for (i = 0; text + i + 0x18 < end; i += 4) {
		w = (u_int *)(iop_mem + text + i);
		/* dispatcher prologue, range check and jump table index */
		if (w[0] == ADDIU_SP_SP(-24) && w[1] == SLTIU_V0_A0(LF_BUFFER_LOAD) && w[2] == BNEZ_V0(3)
		    && w[3] == SW_RA_SP(16) && w[5] == MOVE_V0_ZERO && w[6] == SLL_V0_A0(2)) {
			if (check != NULL) {
				*check = text + i + 4;
			}
			if (entry != NULL) {
				/* the jump table, from the lui and the addiu that load it */
				text = w[7] & IMM_MASK;
				end = (text << 16) + (short)w[9];
				*entry = end + LF_BUFFER_LOAD * 4;
			}
			return;
		}
	}
}

/* Reads from the local snapshot. All addresses are assumed valid. */
static int iop_read(u_int addr, u_int *data)
{
	*data = *(u_int *)(iop_mem + addr);
	return 0;
}

static int iop_write(u_int addr, u_int data)
{
	sceSifDmaData dma;
	u_int base;

	base = addr & ~(EE_QUADWORD_SIZE - 1);
	memcpy(iop_patch_buf, iop_mem + base, sizeof(iop_patch_buf));
	*(u_int *)&iop_patch_buf[addr & (EE_QUADWORD_SIZE - 1)] = data;
	SyncDCache(iop_patch_buf, iop_patch_buf + EE_CACHE_LINE_SIZE - 1);
	dma.data = (u_int)iop_patch_buf;
	dma.addr = base;
	dma.size = sizeof(iop_patch_buf);
	dma.mode = 0;
	DI();
	sceSifSetDma(&dma, 1);
	EI();
	return 0;
}

static int lf_module_load(const char *path, int arglen, const char *args, int mode)
{
	strncpy(lf_arg.module.path, path, LF_PATH_MAX);
	lf_arg.module.path[LF_PATH_MAX - 1] = '\0';
	if (args != NULL) {
		memcpy(lf_arg.module.args, args, arglen);
		lf_arg.module.p.arg_len = arglen;
	} else {
		lf_arg.module.args[0] = '\0';
		lf_arg.module.p.arg_len = 0;
	}
	if (sceSifCallRpc(&lf_client, LF_MODULE_LOAD, mode, &lf_arg, sizeof(lf_arg.module), &lf_arg,
	        sizeof(lf_arg.module.p), NULL, NULL)
	    < 0) {
		return -SCE_ECALLMISS;
	}
	return lf_arg.module.p.result;
}

static int lf_buffer_load(void *addr, int arglen, const char *args, int mode)
{
	lf_arg.buffer.p.addr = addr;
	if (args != NULL) {
		if (arglen > LF_ARG_MAX) {
			memcpy(lf_arg.buffer.args, args, LF_ARG_MAX);
			lf_arg.buffer.arg_len = LF_ARG_MAX;
		} else {
			memcpy(lf_arg.buffer.args, args, arglen);
			lf_arg.buffer.arg_len = arglen;
		}
	} else {
		lf_arg.buffer.arg_len = 0;
	}
	if (sceSifCallRpc(&lf_client, LF_BUFFER_LOAD, mode, &lf_arg, sizeof(lf_arg.buffer), &lf_arg,
	        offsetof(struct lf_buffer_load_arg, unused_08), NULL, NULL)
	    < 0) {
		return -SCE_ECALLMISS;
	}
	return lf_arg.buffer.p.result;
}
