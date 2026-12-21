/* LOADFILE: the EE's module and executable loader, SIF RPC service 0x80000006. */

#include <kernel.h>
#include <modload.h>
#include <kerror.h>
#include <stdio.h>
#include <sifrpc.h>
#include "loadfile.h"

static char __ps2_libinfo__[16] = "PsIIloadfile2340";
ModuleInfo Module = { "LoadModuleByEE", 0x0201 };

#define LF_SERVER       0x80000006
#define LF_VERSION      0xff
#define LF_PRIO         88
#define LF_STACK_SIZE   4096

#define LF_PATHMAX      252
#define LF_ARGMAX       252

#define LF_VAL_BYTE     0
#define LF_VAL_SHORT    1
#define LF_VAL_INT      2

/* The requests of the EE, in the RPC buffer. Module loads put the length
 * of the arguments in the first word, buffer loads the module's address.
 */
typedef union {
	struct {
		union {
			int arglen;
			int mode; /* ELF loads */
			int id;
			void *addr;
		} arg;
		int size;
		char path[LF_PATHMAX];
		char args[LF_ARGMAX];
	} mod;
	struct {
		void *addr;
		int type;
		union {
			u_char c;
			u_short s;
			int i;
		} data;
	} val;
} Request;

/* Replies share a quadword. An ELF load returns the EE's execution context. */
typedef union {
	struct {
		int status;
		int modres; /* NOTE: bug: stale on failure before start or stop, still copied by the EE */
	} mod;
	struct {
		int epc;
		int gp;
		int sp;
		int dummy; /* unused, but part of the layout */
	} elf;
	u_char byte;
	u_short half;
	int word;
} Reply;

static sceSifQueueData queue;
static sceSifServeData server;
static Request request;
static Reply result; /* NOTE: bug: the EE requests 32 bytes for GET_VAL, twice the size of the reply */

static int service(void);
static void *dispatch(u_int fno, void *buf, int size);

int start(int argc, char **argv)
{
	struct ThreadParam param;
	bootmode_t *mode;
	int id;

	FlushDcache();
	mode = QueryBootMode(BOOT_MODE_ILOADP);
	if (mode != NULL) {
		if (mode->data[0] & ILOADP_SIF_INIT) {
			printf(" No SIF service(loadfile)\n");
			return NO_RESIDENT_END;
		}
		if (mode->data[0] & ILOADP_NO_FILEIO) {
			printf(" No LoadFile service\n");
			return NO_RESIDENT_END;
		}
	}
	CpuEnableIntr();
	param.attr = TH_C;
	param.entry = (void (*)())service;
	param.initPriority = LF_PRIO;
	param.stackSize = LF_STACK_SIZE;
	param.option = 0;
	id = CreateThread(&param);
	if (id > 0) {
		StartThread(id, 0);
	} else {
		return NO_RESIDENT_END;
	}
	return RESIDENT_END;
}

static int service(void)
{
	printf("Load File service.(99/11/05)\n");
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&queue, GetThreadId());
	sceSifRegisterRpc(&server, LF_SERVER, dispatch, &request, NULL, NULL, &queue);
	sceSifRpcLoop(&queue);
	return 0;
}

static Reply *load_module(Request *p)
{
	if (IsIllegalBootDevice(p->mod.path)) {
		result.mod.status = KE_ILLEGAL_OBJECT;
		return &result;
	}
	printf("loadmodule: fname %s args %d arg %s\n", p->mod.path, p->mod.arg.arglen, p->mod.args);
	result.mod.status = LoadStartModule(p->mod.path, p->mod.arg.arglen, p->mod.args, &result.mod.modres);
	printf("loadmodule: id %d, ret %d\n", result.mod.status, result.mod.modres);
	return &result;
}

static Reply *load_kmodule(Request *p)
{
	result.mod.status = LoadStartKelfModule(p->mod.path, p->mod.arg.arglen, p->mod.args, &result.mod.modres);
	return &result;
}

static Reply *load_elf(Request *p)
{
	int entry, gp;

	if (IsIllegalBootDevice(p->mod.path)) {
		result.elf.epc = 0;
		return &result;
	}
	printf("loadelf: fname %s secname %s\n", p->mod.path, p->mod.args);
	result.elf.epc = LoadElf(p->mod.path, p->mod.arg.mode, p->mod.args, &entry, &gp);
	if (result.elf.epc < 0) {
		result.elf.epc = 0;
	} else {
		result.elf.epc = entry;
		result.elf.gp = gp;
		result.elf.sp = 0;
	}
	return &result;
}

static Reply *load_kelf(Request *p)
{
	int entry, gp;

	result.elf.epc = LoadKelf(p->mod.path, p->mod.arg.mode, p->mod.args, &entry, &gp);
	if (result.elf.epc < 0) {
		result.elf.epc = 0;
	} else {
		result.elf.epc = entry;
		result.elf.gp = gp;
		result.elf.sp = 0;
	}
	return &result;
}

static Reply *get_value(Request *p)
{
	void *addr = p->val.addr;
	int type = p->val.type;

	printf("get val add %x type %x ", addr, type);
	if (type == LF_VAL_BYTE) {
		result.byte = *(volatile u_char *)addr;
	} else if (type == LF_VAL_SHORT) {
		result.half = *(volatile u_short *)addr;
	} else if (type == LF_VAL_INT) {
		result.word = *(volatile int *)addr;
	}
	printf("ret %x\n", result.word); /* NOTE: bug: byte and halfword reads leave stale high bits */
	return &result;
}

static Reply *set_value(Request *p)
{
	void *addr = p->val.addr;
	int type = p->val.type;

	printf("set val add %x type %x ", addr, type);
	if (type == LF_VAL_BYTE) {
		*(volatile u_char *)addr = p->val.data.c;
	} else if (type == LF_VAL_SHORT) {
		*(volatile u_short *)addr = p->val.data.s;
	} else if (type == LF_VAL_INT) {
		*(volatile int *)addr = p->val.data.i;
	}
	result.word = 0;
	return &result;
}

static Reply *load_buffer(Request *p)
{
	int id;

	printf("loadbuffer: addrres %x args %d arg %s\n", p->mod.arg.addr, p->mod.size, p->mod.args);
	id = LoadModuleBuffer(p->mod.arg.addr);
	if (id < 0) {
		result.mod.status = id;
	} else {
		result.mod.status = StartModule(id, "LBbyEE", p->mod.size, p->mod.args, &result.mod.modres);
	}
	printf("loadbuffer: id %d, ret %d\n", result.mod.status, result.mod.modres);
	return &result;
}

static Reply *stop_module(Request *p)
{
	printf("stopmodule: module id %x args %d arg %s\n", p->mod.arg.id, p->mod.size, p->mod.args);
	result.mod.status = StopModule(p->mod.arg.id, p->mod.size, p->mod.args, &result.mod.modres);
	printf("stopmodule: return %d, result %d\n", result.mod.status, result.mod.modres);
	return &result;
}

static Reply *unload_module(Request *p)
{
	printf("unloadmodule: module id %x\n", p->mod.arg.id);
	result.mod.status = UnloadModule(p->mod.arg.id);
	printf("unloadmodule: return %d\n", result.mod.status);
	return &result;
}

static Reply *search_name(Request *p)
{
	printf("searchbyname: module name %s\n", p->mod.path);
	result.mod.status = SearchModuleByName(p->mod.path);
	printf("searchbyname: return %d\n", result.mod.status);
	return &result;
}

static Reply *search_address(Request *p)
{
	printf("searchbyaddress: address %x\n", p->mod.arg.addr);
	result.mod.status = SearchModuleByAddress(p->mod.arg.addr);
	printf("searchbyaddress: return %d\n", result.mod.status);
	return &result;
}

/* Indexed by the EE loadfile RPC function number, from LF_MOD_LOAD to LF_SEARCH_ADDR. */
static Reply *(*handlers[])(Request *) = { load_module, load_elf, set_value, get_value, load_kmodule, load_kelf,
	load_buffer, stop_module, unload_module, search_name, search_address };

static void *dispatch(u_int fno, void *buf, int size)
{
	if (fno < sizeof(handlers) / sizeof(handlers[0])) {
		return handlers[fno](buf);
	}
	if (fno == LF_VERSION) {
		result.word = *(int *)&__ps2_libinfo__[12];  /* the library version, "2340" */
		return &result;
	}
	return NULL;
}
