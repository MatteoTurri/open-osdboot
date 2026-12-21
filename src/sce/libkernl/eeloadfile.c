/* libkernl 2340: loading and managing IOP modules and EE programs through the
 * loadfile RPC server. */

#include <eekernel.h>
#include <sifrpc.h>
#include <sifdev.h>
#include <string.h>
#include "libkernl_internal.h"

#define LF_SERVER       0x80000006

#define LF_MOD_LOAD     0
#define LF_ELF_LOAD     1
#define LF_SET_VAL      2
#define LF_GET_VAL      3
#define LF_BUF_LOAD     6
#define LF_STOP         7
#define LF_UNLOAD       8
#define LF_SEARCH_NAME  9
#define LF_SEARCH_ADDR  10
#define LF_VERSION      0xff

#define LF_PATHMAX      252
#define LF_ARGMAX       252

/* GET_VAL requests 32 bytes back, SET_VAL just the four result words. */
#define LF_VAL_SIZE     32
#define LF_RESULT_SIZE  (4 * sizeof(int))

typedef struct {
	int result;
	int reserved;       /* unused, but part of the layout */
	char name[LF_PATHMAX];
} lf_name_pkt;

typedef struct {
	int id;             /* module id, or the module's address in IOP memory */
	int arg_len;
	char path[LF_PATHMAX]; /* unused, but part of the layout */
	char args[LF_ARGMAX];
} lf_mod_pkt;

typedef struct {
	union {
		u_int addr;
		int result;
	} p;
	int type;
	union {
		u_char c;
		u_short s;
		u_int i;
	} val;
} lf_val_pkt;

typedef struct {
	union {
		int arg_len;
		int result;
	} p;
	int modres;
	char path[LF_PATHMAX];
	char args[LF_ARGMAX];
} lf_load_pkt;

typedef struct {
	union {
		u_int epc;
		int result;
	} p;
	u_int gp;
	char path[LF_PATHMAX];
	char secname[LF_PATHMAX];
} lf_elf_pkt;

/* Requests and replies share the same buffer. Load and stop replies reserve a second word for the module result. */
typedef union {
	int id;
	u_int addr;
	struct {
		int result;
		int modres;
	} reply;
	lf_name_pkt name;
	lf_mod_pkt mod;
	lf_val_pkt val;
	lf_load_pkt load;
	lf_elf_pkt elf;
} lf_packet;

static int _bind_check = -1;
static char *_lfwildcard = "....";
static lf_packet _senddata __attribute__((aligned(64)));
static sceSifClientData lf_cd __attribute__((aligned(64)));
static char _lfversion[KLIB_VERSION_LEN];

/* Retries until LOADFILE registers its server, then caches the version. */
int _lf_bind(void)
{
	int delay;

	if (_bind_check < 0) {
		while (1) {
			if (sceSifBindRpc(&lf_cd, LF_SERVER, 0) < 0) {
				return -1;
			}
			if (lf_cd.serve != 0) {
				_bind_check = 0; /* NOTE: bug: a failed version query is skipped until reset */
				if (sceSifCallRpc(&lf_cd, LF_VERSION, 0, 0, 0, &_senddata, sizeof(_lfversion), 0, 0)
				    < 0) {
					return -SCE_ECALLMISS;
				}
				memcpy(_lfversion, &_senddata, sizeof(_lfversion));
				return 0;
			}
			delay = SIF_RETRY_DELAY;
			while (delay--)
				;
		}
	}
	return 0;
}

/* Returns nonzero for incompatible versions. Either side can supply the wildcard. */
int _lf_version(void)
{
	char *ver = KLIB_VERSION;
	int mismatch = 0;

	if (memcmp(_lfversion, ver, sizeof(_lfversion)) != 0
	    && memcmp(_lfversion, _lfwildcard, sizeof(_lfversion)) != 0) {
		mismatch = memcmp(ver, _lfwildcard, sizeof(_lfversion)) != 0;
	}
	return mismatch;
}

#define LF_CALL(fno, ssize, rsize) sceSifCallRpc(&lf_cd, (fno), 0, &_senddata, (ssize), &_senddata, (rsize), 0, 0)

#define LF_CHECK_SERVER() { \
	if (_lf_bind() < 0) { \
		return -SCE_EBINDMISS; \
	} \
	if (_lf_version()) { \
		return -SCE_EVERSIONMISS; \
	} \
}

#define LF_SET_MOD_ARGS(len, src) { \
	if (src) { \
		if ((len) > LF_ARGMAX) { \
			memcpy(_senddata.mod.args, (src), LF_ARGMAX); \
			_senddata.mod.arg_len = LF_ARGMAX; \
		} else { \
			memcpy(_senddata.mod.args, (src), (len)); \
			_senddata.mod.arg_len = (len); \
		} \
	} else { \
		_senddata.mod.arg_len = 0; \
	} \
}

#define LF_COPY_PATH(dst, src) { \
	strncpy((dst), (src), LF_PATHMAX); \
	(dst)[LF_PATHMAX - 1] = 0; \
}

int sceSifLoadFileReset(void)
{
	_bind_check = -1;
	memset(_lfversion, 0, sizeof(_lfversion));
	return 0;
}

int _sceSifLoadModuleBuffer(const void *addr, int args, const char *argp, int *result)
{
	int modid;

	LF_CHECK_SERVER();
	_senddata.mod.id = (int)addr;
	LF_SET_MOD_ARGS(args, argp);
	if (LF_CALL(LF_BUF_LOAD, sizeof(_senddata.mod), sizeof(_senddata.reply)) < 0) {
		return -SCE_ECALLMISS;
	}
	modid = _senddata.reply.result;
	*result = _senddata.reply.modres;
	return modid;
}

int sceSifStopModule(int modid, int args, const char *argp, int *result)
{
	int ret;

	LF_CHECK_SERVER();
	_senddata.mod.id = modid;
	LF_SET_MOD_ARGS(args, argp);
	if (LF_CALL(LF_STOP, sizeof(_senddata.mod), sizeof(_senddata.reply)) < 0) {
		return -SCE_ECALLMISS;
	}
	ret = _senddata.reply.result;
	*result = _senddata.reply.modres;
	return ret;
}

int sceSifUnloadModule(int modid)
{
	LF_CHECK_SERVER();
	_senddata.id = modid;
	if (LF_CALL(LF_UNLOAD, sizeof(_senddata.id), sizeof(_senddata.reply.result)) < 0) {
		return -SCE_ECALLMISS;
	}
	return _senddata.reply.result;
}

int sceSifSearchModuleByName(const char *modulename)
{
	LF_CHECK_SERVER();
	LF_COPY_PATH(_senddata.name.name, modulename);
	if (LF_CALL(LF_SEARCH_NAME, sizeof(_senddata), sizeof(_senddata.name.result)) < 0) {
		return -SCE_ECALLMISS;
	}
	return _senddata.name.result;
}

int sceSifSearchModuleByAddress(const void *addr)
{
	LF_CHECK_SERVER();
	_senddata.addr = (u_int)addr;
	if (LF_CALL(LF_SEARCH_ADDR, sizeof(_senddata.addr), sizeof(_senddata.reply.result)) < 0) {
		return -SCE_ECALLMISS;
	}
	return _senddata.reply.result;
}

int sceSifLoadModuleBuffer(const void *addr, int args, const char *argp)
{
	int result;

	return _sceSifLoadModuleBuffer(addr, args, argp, &result);
}

int sceSifLoadStartModuleBuffer(const void *addr, int args, const char *argp, int *result)
{
	return _sceSifLoadModuleBuffer(addr, args, argp, result);
}

int _sceSifLoadModule(const char *filename, int args, const char *argp, int *result, int fno)
{
	int modid;

	LF_CHECK_SERVER();
	LF_COPY_PATH(_senddata.load.path, filename);
	if (argp) {
		if (args > LF_ARGMAX) {
			memcpy(_senddata.load.args, argp, LF_ARGMAX);
			_senddata.load.p.arg_len = LF_ARGMAX;
		} else {
			memcpy(_senddata.load.args, argp, args);
			_senddata.load.p.arg_len = args;
		}
	} else {
		_senddata.load.args[0] = 0;
		_senddata.load.p.arg_len = 0;
	}
	if (LF_CALL(fno, sizeof(_senddata.load), sizeof(_senddata.reply)) < 0) {
		return -SCE_ECALLMISS;
	}
	modid = _senddata.load.p.result;
	*result = _senddata.load.modres;
	return modid;
}

int sceSifLoadModule(const char *filename, int args, const char *argp)
{
	int result;

	return _sceSifLoadModule(filename, args, argp, &result, LF_MOD_LOAD);
}

int sceSifLoadStartModule(const char *filename, int args, const char *argp, int *result)
{
	return _sceSifLoadModule(filename, args, argp, result, LF_MOD_LOAD);
}

int _sceSifLoadElfPart(const char *name, const char *secname, sceExecData *data, int fno)
{
	LF_CHECK_SERVER();
	LF_COPY_PATH(_senddata.elf.path, name);
	LF_COPY_PATH(_senddata.elf.secname, secname);
	if (LF_CALL(fno, sizeof(_senddata.elf), sizeof(sceExecData)) < 0) {
		return -SCE_ECALLMISS;
	}
	if (_senddata.elf.p.result == 0) {
		return -SCE_ELOADMISS;
	}
	data->epc = _senddata.elf.p.epc;
	data->gp = _senddata.elf.gp;
	return 0;
}

int sceSifLoadElfPart(const char *name, const char *secname, sceExecData *data)
{
	return _sceSifLoadElfPart(name, secname, data, LF_ELF_LOAD);
}

int sceSifLoadElf(const char *name, sceExecData *data)
{
	return _sceSifLoadElfPart(name, "all", data, LF_ELF_LOAD);
}

int sceSifGetIopAddr(u_int addr, void *val, int type)
{
	if (_lf_bind() < 0) {
		return -SCE_EBINDMISS;
	}
	if (type < SCE_SIF_TYPECHAR || type > SCE_SIF_TYPEINT) {
		return -SCE_ETYPEMISS;
	}
	_senddata.val.p.addr = addr;
	_senddata.val.type = type;
	if (LF_CALL(LF_GET_VAL, LF_VAL_SIZE, LF_VAL_SIZE) < 0) { /* NOTE: bug: DMA reads 16 bytes past result */
		return -SCE_ECALLMISS;
	}
	if (type == SCE_SIF_TYPECHAR) {
		*(u_char *)val = _senddata.val.p.result;
	} else if (type == SCE_SIF_TYPESHORT) {
		*(u_short *)val = _senddata.val.p.result;
	} else if (type == SCE_SIF_TYPEINT) {
		*(u_int *)val = _senddata.val.p.result;
	} else {
		return -SCE_ETYPEMISS; /* redundant as written */
	}
	return 0;
}

int sceSifSetIopAddr(u_int addr, void *val, int type)
{
	if (_lf_bind() < 0) {
		return -SCE_EBINDMISS;
	}
	_senddata.val.p.addr = addr;
	_senddata.val.type = type;
	if (type == SCE_SIF_TYPECHAR) {
		_senddata.val.val.c = *(u_char *)val;
	} else if (type == SCE_SIF_TYPESHORT) {
		_senddata.val.val.s = *(u_short *)val;
	} else if (type == SCE_SIF_TYPEINT) {
		_senddata.val.val.i = *(u_int *)val;
	} else {
		return -SCE_ETYPEMISS;
	}
	if (LF_CALL(LF_SET_VAL, LF_VAL_SIZE, LF_RESULT_SIZE) < 0) {
		return -SCE_ECALLMISS;
	}
	return 0;
}
