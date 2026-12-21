/*
 * MODLOAD: the loader of the IOP's modules once the system is up. A thread of
 * its own loads, starts, stops and unloads them, one request at a time.
 * A reboot handler runs the updater named on the command line.
 */

#include <kernel.h>
#include <sysmem.h>
#include <iopregs.h>
#include <sysclib.h>
#include <stdio.h>
#include <ioman.h>
#include <kerror.h>
#include <execfmt.h>
#include <modload.h>
#include "mlpriv.h"

ModuleInfo Module = { "Moldule_File_loader", 0x0205 };

static char __ps2_libinfo__[16] = "PsIImodload 2340"; /* unused, but part of the layout */

extern struct _iop_library _exp_modload;

/* the loader thread */
#define MODLOAD_PRIO        8
#define MODLOAD_STACK       0x1000

/* the event flag of a request, set when it is done */
#define EVF_DONE            1

/* the requests to the loader thread */
#define REQ_LOAD            0
#define REQ_START           1
#define REQ_LOAD_BUFFER     2
#define REQ_LOAD_START      3
#define REQ_STOP            4
#define REQ_SELF_STOP       5
#define REQ_UNLOAD          6
#define REQ_SELF_UNLOAD     7

/* a request to the loader thread */
typedef struct {
	char command;               /* REQ_* */
	char position;              /* ALLOC_* */
	char access;                /* LDOPT_ACCESS_* */
	int modid;
	int caller;                 /* the module that asks to stop one, or the thread SelfUnloadModule() ends */
	const char *name;           /* of the file; also the first argument of start() */
	void *buffer;               /* the image of REQ_LOAD_BUFFER */
	int arglen;
	const char *args;
	void *distaddr;
	int distoffset;
	int *result;                /* what start() or stop() returned */
	int *ret;                   /* the id of the module, or an error */
	int evfid;                  /* set when done; 0 if the loader thread made the request */
	LDfilefunc *functable;
	void *funcopt;
} ModuleRequest;

/* a block in an area of AllocLoadMemory(): the record of a module, then the module, follow it */
typedef struct {
	struct queue link;          /* in the area, by address */
	u_int size;                 /* from the block to the end of the module's bss */
	u_int unused_0c;            /* unused, but part of the layout */
} LoadBlock;

/* an area of AllocLoadMemory() */
typedef struct {
	struct queue link;          /* in the list of the areas */
	u_int unused_08[2];         /* unused, but part of the layout */
	LoadBlock blocks;           /* the head of its blocks, a block of its own size */
} LoadMemory;

/* the start of an IRX module, as far as ProbeExecutableObject() reads it */
typedef struct {
	Elf32_Ehdr ehdr;
	Elf32_Phdr phdr[2];         /* the iopmod, then the module */
	struct iopmod iopmod;
} IrxHead;

/* the offset of seek_read() that reads on from where the file is */
#define NO_SEEK             -1

/* what the stack must keep, besides the section headers of a module read in place */
#define STACK_MARGIN        768

/* the updater a reboot of the IOP names is loaded there */
#define UPDATER_ADDR        0x100000
#define UPDATER_MAX_ARGS    16

/* the priority of the updater among the reboot handlers: after those of 0, before THREADMAN's of 2 and 3 */
#define UPDATER_PRIO        1

/* the kinds of updater, in the high byte of the value of BOOT_MODE_RESET */
#define UPDATER_KIND_MODULE 0       /* an updater that is an IRX module */

/*
 * The devices modules may be loaded from: four characters of the name, XORed
 * with a key so that the names are not in the module as plain strings.
 */
#define BOOTDEV_KEY         0x72e7c42f
#define BOOTDEV_ROM         (('r' << 16 | 'o' << 8 | 'm') ^ (BOOTDEV_KEY >> 8))
#define BOOTDEV_HOST        (('h' << 24 | 'o' << 16 | 's' << 8 | 't') ^ BOOTDEV_KEY)
#define BOOTDEV_CDRO        (('c' << 24 | 'd' << 16 | 'r' << 8 | 'o') ^ BOOTDEV_KEY)
#define BOOTDEV_ATFI        (('a' << 24 | 't' << 16 | 'f' << 8 | 'i') ^ BOOTDEV_KEY)

/* the return address of the function: where in the calling module it was called from */
#define GetRA()             ({ void *ra; __asm__ volatile ("move %0, $31" : "=r" (ra)); ra; })

/* the blocks of an area of AllocLoadMemory() start on this boundary */
#define LOAD_BLOCK_ALIGN    16

typedef int (*ModuleEntry)(int argc, char **argv, void *unused, ModuleInfo_t *mi);

/* the state of the loader */
struct {
	int thid;                   /* the loader thread */
	int sema;                   /* one request at a time */
	int evfid;                  /* the end of a request */
	CheckKelfPath_t check_kelf_path;
	SecrCardBootFile_t secr_card_boot_file;
	SecrDiskBootFile_t secr_disk_boot_file;
	SetLoadfileCallbacks_t set_loadfile_callbacks;
	struct queue load_memory;   /* the areas of AllocLoadMemory() */
} modload;

static int ioman_before_open(void *opt, const char *filename, int flag);
static int ioman_after_open(void *opt, int fd);
static int ioman_close(void *opt, int fd);
static int ioman_set_buf_size(void *opt, int fd, int nbyte);
static int ioman_before_read(void *opt, int fd, int nbyte);
static int ioman_read(void *opt, int fd, void *buf, int nbyte);
static int ioman_lseek(void *opt, int fd, long offset, int whence);
static int ioman_getfsize(void *opt, int fd);

/* the file functions of the loader, when the caller gives none */
static LDfilefunc ioman_functable = {
	ioman_before_open,
	ioman_after_open,
	ioman_close,
	ioman_set_buf_size,
	ioman_before_read,
	ioman_read,
	ioman_lseek,
	ioman_getfsize,
};

static int loader_thread(ModuleRequest *req);
static int run_request(ModuleRequest *req);
static ModuleInfo_t *search_module_by_id(int modid);
static int check_load_memory(LoadMemory *mem);
static int start_updater(void *next, int delayed);
static int start_module(ModuleInfo_t *mi, const char *name, int arglen, const char *args, int *result);
static int stop_module(ModuleInfo_t *mi, int command, int caller, int arglen, const char *args, int *result);
static int unload_module(ModuleInfo_t *mi);
static ModuleInfo_t *load_whole_file(ModuleRequest *req, int fd, int size, FileInfo_t *fi, int *memflags, int *result);
static ModuleInfo_t *load_in_place(ModuleRequest *req, int fd, FileInfo_t *fi, int *memflags, int *result);
static ModuleInfo_t *load_module_file(ModuleRequest *req, int *result);
static int open_module_file(LDfilefunc *functable, void *funcopt, const char *name, int *size);
static void *read_whole_file(LDfilefunc *functable, void *funcopt, int fd, int *result, int size, int position);
static int seek_read(LDfilefunc *functable, void *funcopt, int fd, int offset, void *buf, int size, int *result);
static ModuleInfo_t *load_module_buffer(void *buffer, int position, void *distaddr, int distoffset, int *result);
static int blocks_overlap(u_int addr, int size, u_int block, int block_size);
static void *alloc_from_load_memory(FileInfo_t *fi, void *area, int offset, int *result);
static int alloc_module_memory(void *image, FileInfo_t *fi, int position, void *distaddr, int distoffset, int *result);
static void free_module_memory(ModuleInfo_t *mi, int memflags);
static int ld_open(LDfilefunc *functable, void *funcopt, const char *name, int flags);
static char *cut_spaces(char *s);
static char *skip_word(char *s);
static void split_args(char *s, int *argc, char **argv, int max);

int start(int argc, char *argv[])
{
	struct ThreadParam thparam;
	struct SemaParam semaparam;
	struct EventFlagParam efparam;
	bootmode_t *mode;

	if (RegisterLibraryEntries(&_exp_modload) < 0)
		return NO_RESIDENT_END;
	mode = QueryBootMode(BOOT_MODE_RESET);
	if (mode != NULL && RESET_KIND(mode->value) == RESET_UPDATE)
		AddRebootNotifyHandler(start_updater, UPDATER_PRIO, NULL);
	thparam.attr = TH_C;
	thparam.entry = (void (*)())loader_thread;
	thparam.initPriority = MODLOAD_PRIO;
	thparam.stackSize = MODLOAD_STACK;
	thparam.option = 0;
	modload.thid = CreateThread(&thparam);
	semaparam.attr = SA_THFIFO;
	semaparam.initCount = 1;
	semaparam.maxCount = 1;
	semaparam.option = 0;
	modload.sema = CreateSema(&semaparam);
	efparam.attr = EA_SINGLE;
	efparam.initPattern = 0;
	efparam.option = 0;
	modload.evfid = CreateEventFlag(&efparam);
	list_init(&modload.load_memory);
	return RESIDENT_END;
}

void *AllocLoadMemory(int type, u_int size, void *addr)
{
	LoadMemory *mem;

	mem = AllocSysMemory(type, size, addr);
	if (mem == NULL)
		return NULL;
	memset(mem, -1, sizeof(LoadMemory));
	list_init(&mem->blocks.link);
	mem->blocks.size = sizeof(LoadBlock);
	list_insert(&modload.load_memory, &mem->link);
	return mem;
}

int FreeLoadMemory(void *area)
{
	LoadMemory *mem = area;

	if (check_load_memory(mem) != KE_OK)
		return KE_ERROR;
	if (!list_empty(&mem->blocks.link))
		return KE_MEMINUSE;
	list_remove(&mem->link);
	return FreeSysMemory(mem);
}

int LoadModuleWithOption(const char *name, const LMWOoption *option)
{
	ModuleRequest req;
	LDfilefunc *functable;
	int position = option->position;
	int access = option->access;

	if (position < ALLOC_FIRST || position > ALLOC_ADDRESS)
		return KE_ILLEGAL_POSITION;
	if (access != LDOPT_ACCESS_WHOLE && access != LDOPT_ACCESS_SEEK && access != LDOPT_ACCESS_STREAM)
		return KE_ILLEGAL_ACCESS;
	req.command = REQ_LOAD;
	req.position = option->position;
	req.access = option->access;
	req.name = name;
	req.buffer = NULL;
	req.distaddr = option->distaddr;
	req.distoffset = option->distoffset;
	functable = option->functable;
	if (functable == NULL)
		functable = &ioman_functable;
	req.functable = functable;
	req.funcopt = option->funcopt;
	return run_request(&req);
}

int LoadModuleAddress(const char *name, void *addr, int offset)
{
	ModuleRequest req;

	req.command = REQ_LOAD;
	if (addr != NULL)
		req.position = ALLOC_ADDRESS;
	else
		req.position = ALLOC_FIRST;
	req.access = LDOPT_ACCESS_WHOLE;
	req.name = name;
	req.buffer = NULL;
	req.distaddr = addr;
	req.distoffset = offset;
	req.functable = &ioman_functable;
	req.funcopt = NULL;
	return run_request(&req);
}

int LoadModule(const char *name)
{
	return LoadModuleAddress(name, NULL, 0);
}

int LoadModuleBufferAddress(void *buffer, void *addr, int offset)
{
	ModuleRequest req;

	req.command = REQ_LOAD_BUFFER;
	if (addr != NULL)
		req.position = ALLOC_ADDRESS;
	else
		req.position = ALLOC_FIRST;
	req.buffer = buffer;
	req.access = 0;
	req.name = NULL;
	req.distaddr = addr;
	req.distoffset = offset;
	return run_request(&req);
}

int LoadModuleBuffer(void *buffer)
{
	return LoadModuleBufferAddress(buffer, NULL, 0);
}

int LoadStartModule(const char *name, int arglen, const char *args, int *result)
{
	ModuleRequest req;

	req.command = REQ_LOAD_START;
	req.access = LDOPT_ACCESS_WHOLE;
	req.name = name;
	req.position = ALLOC_FIRST;
	req.buffer = NULL;
	req.distaddr = NULL;
	req.distoffset = 0;
	req.arglen = arglen;
	req.args = args;
	req.result = result;
	req.functable = &ioman_functable;
	req.funcopt = NULL;
	return run_request(&req);
}

int StartModule(int modid, const char *name, int arglen, const char *args, int *result)
{
	ModuleRequest req;

	req.modid = modid;
	req.command = REQ_START;
	req.name = name;
	req.arglen = arglen;
	req.args = args;
	req.result = result;
	return run_request(&req);
}

int StopModule(int modid, int arglen, const char *args, int *result)
{
	ModuleRequest req;
	void *ra = GetRA();
	int caller;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	caller = SearchModuleByAddress(ra);
	if (caller < 0) {
		Kprintf("StopModule(): panic !!! call from unknown Module !!!\n");
		return KE_CAN_NOT_STOP;
	}
	req.command = REQ_STOP;
	req.modid = modid;
	req.caller = caller;
	req.name = NULL;
	req.arglen = arglen;
	req.args = args;
	req.result = result;
	return run_request(&req);
}

int UnloadModule(int modid)
{
	ModuleRequest req;

	req.modid = modid;
	req.command = REQ_UNLOAD;
	req.name = NULL;
	req.arglen = 0;
	req.args = NULL;
	req.result = NULL;
	return run_request(&req);
}

int SelfStopModule(int arglen, const char *args, int *result)
{
	ModuleRequest req;
	void *ra = GetRA();
	int modid;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	modid = SearchModuleByAddress(ra);
	if (modid < 0) {
		Kprintf("SelfStopModule(): panic !!! call from unknown Module !!!\n");
		return KE_ILLEGAL_CONTEXT;
	}
	req.command = REQ_SELF_STOP;
	req.modid = modid;
	req.caller = modid;
	req.name = NULL;
	req.arglen = arglen;
	req.args = args;
	req.result = result;
	return run_request(&req);
}

void SelfUnloadModule(void)
{
	ModuleRequest req;
	void *ra = GetRA();
	int thid, modid;
	int ret, error;
	u_long bits;

	if (QueryIntrContext()) {
		Kprintf("SelfUnloadModule(): panic !!! illegal context !!!\n");
	} else if ((thid = GetThreadId()) < 0) {
		Kprintf("SelfUnloadModule(): panic !!! can't get ThreadID !!!\n");
	} else if ((modid = SearchModuleByAddress(ra)) < 0) {
		Kprintf("SelfUnloadModule(): panic !!! call from unknown Module !!!\n");
	} else {
		req.command = REQ_SELF_UNLOAD;
		req.modid = modid;
		req.caller = thid;
		req.name = NULL;
		req.arglen = 0;
		req.args = NULL;
		req.result = NULL;
		req.ret = &ret;
		if (thid == modload.thid) {
			Kprintf("SelfUnloadModule(): panic !!! Unexpected case !!!\n");
		} else {
			req.evfid = modload.evfid;
			if ((error = WaitSema(modload.sema)) < 0) {
				Kprintf("SelfUnloadModule(): panic !!! Unload fail semerror=%d !!!\n", error);
			} else {
				StartThread(modload.thid, (u_long)&req);
				/* the loader thread runs, unloads the module and deletes this thread */
				ChangeThreadPriority(TH_SELF, USER_LOWEST_PRIORITY);
				WaitEventFlag(modload.evfid, EVF_DONE, WEF_OR | WEF_CLEAR, &bits);
				SignalSema(modload.sema);
				/* reached only if the unload failed */
				Kprintf("SelfUnloadModule(): panic !!! Unload fail error=%d !!!\n", ret);
			}
		}
	}
	for (;;) {
		SleepThread();
		Kprintf("Thread 0x%x. Unload Fail\n", GetThreadId());
	}
}

int SearchModuleByName(const char *name)
{
	ModuleInfo_t *mi;
	int modid;
	int oldstat;

	CpuSuspendIntr(&oldstat);
	modid = 0;
	for (mi = GetLoadcoreInternalData()->image_info; mi != NULL; mi = mi->next) {
		if (strcmp(name, mi->name) == 0 && modid < mi->id)
			modid = mi->id;
	}
	CpuResumeIntr(oldstat);
	return modid != 0 ? modid : KE_UNKNOWN_MODULE;
}

int SearchModuleByAddress(const void *addr)
{
	ModuleInfo_t *mi;
	int modid = KE_UNKNOWN_MODULE;
	int oldstat;

	CpuSuspendIntr(&oldstat);
	mi = SearchModuleCBByAddr((void *)addr);
	CpuResumeIntr(oldstat);
	if (mi != NULL)
		modid = mi->id;
	return modid;
}

int LoadStartKelfModule(const char *name, int arglen, const char *args, int *result)
{
	return KE_ERROR;
}

int GetModuleIdListByName(const char *name, int *list, int size, int *count)
{
	ModuleInfo_t *mi;
	int found, stored;
	int oldstat;

	found = 0;
	CpuSuspendIntr(&oldstat);
	stored = 0;
	for (mi = GetLoadcoreInternalData()->image_info; mi != NULL; mi = mi->next) {
		if (name != NULL && strcmp(name, mi->name) != 0)
			continue;
		if (stored < size) {
			*list++ = mi->id;
			stored++;
		}
		found++;
	}
	CpuResumeIntr(oldstat);
	if (count != NULL)
		*count = found;
	return stored;
}

int GetModuleIdList(int *list, int size, int *count)
{
	return GetModuleIdListByName(NULL, list, size, count);
}

int ReferModuleStatus(int modid, ModuleStatus *status)
{
	ModuleInfo_t *mi;
	int oldstat;

	CpuSuspendIntr(&oldstat);
	for (mi = GetLoadcoreInternalData()->image_info; mi != NULL; mi = mi->next) {
		if (modid == mi->id) {
			status->name[0] = '\0';
			if (mi->name != NULL)
				strncpy(status->name, mi->name, sizeof(status->name));
			status->name[sizeof(status->name) - 1] = '\0';
			status->version = mi->version;
			status->id = mi->id;
			status->flags = mi->flags;
			status->entry_addr = mi->entry;
			status->gp_value = mi->gp;
			status->text_addr = mi->text_start;
			status->text_size = mi->text_size;
			status->data_size = mi->data_size;
			status->bss_size = mi->bss_size;
			CpuResumeIntr(oldstat);
			return KE_OK;
		}
	}
	CpuResumeIntr(oldstat);
	return KE_UNKNOWN_MODULE;
}

/* The loader thread, started for each request; the requester waits on the event flag. */
static int loader_thread(ModuleRequest *req)
{
	ModuleInfo_t *mi;
	int result;
	int thid;

	switch (req->command) {
	case REQ_LOAD:
		mi = load_module_file(req, &result);
		ChangeThreadPriority(TH_SELF, MODLOAD_PRIO);
		if (result != 0)
			*req->ret = result;
		else
			*req->ret = mi->id;
		break;
	case REQ_LOAD_BUFFER:
		result = 0;
		mi = load_module_buffer(req->buffer, req->position, req->distaddr, req->distoffset, &result);
		if (result != 0)
			*req->ret = result;
		else
			*req->ret = mi->id;
		break;
	case REQ_START:
		mi = search_module_by_id(req->modid);
		if (mi == NULL) {
			*req->ret = KE_UNKNOWN_MODULE;
			break;
		}
		*req->ret = mi->id;
		result = start_module(mi, req->name, req->arglen, req->args, req->result);
		if (result != 0)
			*req->ret = result;
		break;
	case REQ_LOAD_START:
		mi = load_module_file(req, &result);
		ChangeThreadPriority(TH_SELF, MODLOAD_PRIO);
		if (result != 0) {
			*req->ret = result;
			break;
		}
		*req->ret = mi->id;
		result = start_module(mi, req->name, req->arglen, req->args, req->result);
		if (result != 0)
			*req->ret = result;
		break;
	case REQ_STOP:
	case REQ_SELF_STOP:
		mi = search_module_by_id(req->modid);
		if (mi == NULL) {
			*req->ret = KE_UNKNOWN_MODULE;
			break;
		}
		*req->ret = mi->id;
		result = stop_module(mi, req->command, req->caller, req->arglen, req->args, req->result);
		if (result != 0)
			*req->ret = result;
		break;
	case REQ_UNLOAD:
	case REQ_SELF_UNLOAD:
		mi = search_module_by_id(req->modid);
		if (mi == NULL) {
			*req->ret = KE_UNKNOWN_MODULE;
		} else {
			*req->ret = mi->id;
			result = unload_module(mi);
			if (result != 0)
				*req->ret = result;
		}
		/* the module is gone: end the thread that asked, and let the next request in */
		if (req->command == REQ_SELF_UNLOAD && *req->ret >= 0) {
			thid = req->caller;
			ChangeThreadPriority(TH_SELF, HIGHEST_PRIORITY);
			TerminateThread(thid);
			DeleteThread(thid);
			SignalSema(modload.sema);
			return 0;
		}
		break;
	}
	if (req->evfid != 0) {
		ChangeThreadPriority(TH_SELF, HIGHEST_PRIORITY);
		SetEventFlag(req->evfid, EVF_DONE);
	}
	return 0;
}

/* Runs a request in the loader thread, or at once if the caller is that thread; returns its result. */
static int run_request(ModuleRequest *req)
{
	int ret;
	u_long bits;
	int thid, error;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	thid = GetThreadId();
	if (thid < 0)
		return thid;
	req->ret = &ret;
	if (thid == modload.thid) {
		req->evfid = 0;
		loader_thread(req);
	} else {
		req->evfid = modload.evfid;
		if ((error = WaitSema(modload.sema)) < 0)
			return error;
		StartThread(modload.thid, (u_long)req);
		WaitEventFlag(modload.evfid, EVF_DONE, WEF_OR | WEF_CLEAR, &bits);
		SignalSema(modload.sema);
	}
	return ret;
}

static ModuleInfo_t *search_module_by_id(int modid)
{
	ModuleInfo_t *mi;

	for (mi = GetLoadcoreInternalData()->image_info; mi != NULL; mi = mi->next) {
		if (modid == mi->id)
			return mi;
	}
	return NULL;
}

/* KE_OK if mem is an area of AllocLoadMemory() */
static int check_load_memory(LoadMemory *mem)
{
	struct queue *p;

	for (p = modload.load_memory.next; p != &modload.load_memory; p = p->next) {
		if (p == &mem->link)
			return KE_OK;
	}
	return KE_ERROR;
}

/*
 * The reboot handler of an update reboot: loads the updater the command line
 * of the reboot names, and runs it. Returns 0 if there is no command line;
 * stops at a break if the updater cannot be loaded or once it returns, and
 * returns 0 after it.
 */
static int start_updater(void *next, int delayed)
{
	char *argv[UPDATER_MAX_ARGS];
	ModuleRequest req;
	int argc;
	int result;
	ModuleInfo_t *mi;
	bootmode_t *mode;
	int kind;
	u_int gp;

	gp = GetGP();
	kind = UPDATER_KIND_MODULE;
	mode = QueryBootMode(BOOT_MODE_RESET);
	if (mode != NULL)
		kind = RESET_UPDATER(mode->value);
	mode = QueryBootMode(BOOT_MODE_CMD);
	if (mode == NULL) {
		printf("Reboot fail! need file name argument\n");
		return 0;
	}
	memset(argv, 0, sizeof(argv));
	split_args((char *)mode->data[0], &argc, argv, UPDATER_MAX_ARGS - 1);
	mi = NULL;
	if (kind == UPDATER_KIND_MODULE) {
		req.position = ALLOC_ADDRESS;
		req.access = LDOPT_ACCESS_WHOLE;
		req.distaddr = (void *)UPDATER_ADDR;
		req.distoffset = 0;
		req.functable = &ioman_functable;
		req.funcopt = NULL;
		req.name = argv[0];
		mi = load_module_file(&req, &result);
	} else {
		result = KE_ERROR;
	}
	if (result != 0) {
		printf("updater '%s' can't load\n", argv[0]);
		BREAK();
		return 0;
	}
	SetGP(mi->gp);
	result = ((ModuleEntry)mi->entry)(argc, argv, NULL, mi);
	SetGP(gp);
	printf("return from updater '%s' return value = %d\n", argv[0], result);
	BREAK();
	return 0;
}

/* Each argument follows the previous string in buf, starting with the name. */
#define BUILD_ARGV(argv, argc, buf, args, arglen, p) \
    { \
        (argv)[0] = (buf); \
        (argc) = 1; \
        (p) = &(buf)[strlen(buf) + 1]; \
        if ((arglen) > 0) { \
            (argv)[1] = (p); \
            memcpy((p), (args), (arglen)); \
            for (; (p) < (argv)[1] + (arglen); (argc)++) { \
                (argv)[argc] = (p); \
                (p) += strlen((p)) + 1; \
            } \
        } \
        (argv)[argc] = NULL; \
    }

/*
 * Calls the start() of a module with its name and the arguments, a sequence
 * of strings, as argv.
 */
static int start_module(ModuleInfo_t *mi, const char *name, int arglen, const char *args, int *result)
{
	char *p;
	char *buf;
	char **argv;
	int argc;
	int ret;
	int oldstat;
	u_int gp;

	gp = GetGP();
	if (MSTF_MASK(mi->flags) != MSTF_LOADED)
		return KE_ALREADY_STARTED;
	for (p = (char *)args, argc = 1; p < args + arglen; argc++)
		p += strlen(p) + 1;
	buf = __builtin_alloca(arglen + strlen(name) + 1);
	argv = __builtin_alloca((argc + 1) * sizeof(char *));
	strcpy(buf, name);
	BUILD_ARGV(argv, argc, buf, args, arglen, p);
	mi->flags = (mi->flags & ~MSTF_STATE) | MSTF_STARTING;
	SetGP(mi->gp);
	ret = ((ModuleEntry)mi->entry)(argc, argv, NULL, mi);
	SetGP(gp);
	ChangeThreadPriority(TH_SELF, MODLOAD_PRIO);
	if (result != NULL)
		*result = ret;
	mi->flags &= ~MSTF_STATE;
	switch (MODULE_END_CODE(ret)) {
	case RESIDENT_END:
		mi->flags |= MSTF_RESIDENT;
		break;
	case REMOVABLE_RESIDENT_END:
		mi->flags |= MSTF_REMOVABLE | MSTF_RESIDENT;
		break;
	case NO_RESIDENT_END:
	default:
		CpuSuspendIntr(&oldstat);
		UnLinkLibraryEntries((void *)mi->text_start, mi->text_size);
		ReleaseModule(mi);
		free_module_memory(mi, mi->flags);
		CpuResumeIntr(oldstat);
		break;
	}
	return KE_OK;
}

/*
 * Calls the start() of a module to stop it, with a negative argc: argv holds
 * "other" or "self", whoever asks, then the arguments.
 */
static int stop_module(ModuleInfo_t *mi, int command, int caller, int arglen, const char *args, int *result)
{
	char *p;
	char *buf;
	char **argv;
	int argc;
	int ret;
	u_int gp;

	gp = GetGP();
	switch (MSTF_MASK(mi->flags)) {
	case MSTF_LOADED:
	case MSTF_STARTING:
		return KE_NOT_STARTED;
	case MSTF_STOPPING:
	case MSTF_SELFSTOPPING:
		return KE_ALREADY_STOPPING;
	case MSTF_STOPPED:
	case MSTF_SELFSTOPPED:
		return KE_ALREADY_STOPPED;
	}
	if (!(mi->flags & MSTF_REMOVABLE))
		return KE_NOT_REMOVABLE;
	if (command == REQ_STOP && caller == mi->id)
		return KE_CAN_NOT_STOP;
	for (p = (char *)args, argc = 1; p < args + arglen; argc++)
		p += strlen(p) + 1;
	buf = __builtin_alloca(arglen + 1);     /* NOTE: bug: no room for the name before the arguments */
	argv = __builtin_alloca((argc + 1) * sizeof(char *));
	strcpy(buf, command == REQ_STOP ? "other" : "self");
	BUILD_ARGV(argv, argc, buf, args, arglen, p);
	mi->flags &= ~MSTF_STATE;
	mi->flags |= command == REQ_STOP ? MSTF_STOPPING : MSTF_SELFSTOPPING;
	SetGP(mi->gp);
	ret = ((ModuleEntry)mi->entry)(-argc, argv, NULL, mi);
	SetGP(gp);
	ChangeThreadPriority(TH_SELF, MODLOAD_PRIO);
	if (result != NULL)
		*result = ret;
	mi->flags &= ~MSTF_STATE;
	switch (MODULE_END_CODE(ret)) {
	case RESIDENT_END:
		mi->flags |= MSTF_RESIDENT;
		return KE_CAN_NOT_STOP;
	case NO_RESIDENT_END:
		mi->flags |= command == REQ_STOP ? MSTF_STOPPED : MSTF_SELFSTOPPED;
		return KE_OK;
	case REMOVABLE_RESIDENT_END:
	default:
		mi->flags |= MSTF_REMOVABLE | MSTF_RESIDENT;
		return KE_CAN_NOT_STOP;
	}
}

static int unload_module(ModuleInfo_t *mi)
{
	int oldstat;

	if (!(mi->flags & MSTF_REMOVABLE) && MSTF_MASK(mi->flags) != MSTF_LOADED)
		return KE_NOT_REMOVABLE;
	if (MSTF_MASK(mi->flags) != MSTF_STOPPED && MSTF_MASK(mi->flags) != MSTF_SELFSTOPPED
	    && MSTF_MASK(mi->flags) != MSTF_LOADED)
		return KE_NOT_STOPPED;
	CpuSuspendIntr(&oldstat);
	UnLinkLibraryEntries((void *)mi->text_start, mi->text_size);
	ReleaseModule(mi);
	free_module_memory(mi, mi->flags);
	CpuResumeIntr(oldstat);
	return KE_OK;
}

/* The device of path, after its spaces, followed by a unit number or by ':'. */
int IsIllegalBootDevice(const char *path)
{
	u_int dev;
	int unit;

	do
		dev = *path++;
	while (dev == ' ');
	dev = (dev << 8) | *path++;
	dev = (dev << 8) | *path++;
	dev = (dev << 8) | *path;
	dev ^= BOOTDEV_KEY;
	if ((dev >> 8) == BOOTDEV_ROM)
		goto unit;
	path++;
	if (dev == BOOTDEV_HOST)
		goto unit;
	if (dev == BOOTDEV_CDRO && *path++ == 'm')
		goto unit;
	if (dev == BOOTDEV_ATFI && *path++ == 'l' && *path++ == 'e')
		goto unit;
	return 1;
unit:
	unit = *path;
	return unit < '0' || unit > ':';
}

/* Reads the whole file into a buffer, then loads the module from it. */
static ModuleInfo_t *load_whole_file(ModuleRequest *req, int fd, int size, FileInfo_t *fi, int *memflags, int *result)
{
	LDfilefunc *functable;
	void *funcopt;
	void *image;
	int oldstat;

	functable = req->functable;
	funcopt = req->funcopt;
	/* the file goes at the other end of memory from the module */
	image = read_whole_file(functable, funcopt, fd, result, size,
	    req->position == ALLOC_LAST ? ALLOC_FIRST : ALLOC_LAST);
	if (image == NULL)
		return NULL;
	CpuSuspendIntr(&oldstat);
	*memflags = alloc_module_memory(image, fi, req->position, req->distaddr, req->distoffset, result);
	CpuResumeIntr(oldstat);
	if (*memflags == 0) {
		FreeSysMemory(image);
		return NULL;
	}
	LoadExecutableObject(image, fi);
	CpuSuspendIntr(&oldstat);
	FreeSysMemory(image);
	CpuResumeIntr(oldstat);
	return (ModuleInfo_t *)fi->text_start - 1;
}

/*
 * Reads the module from the file into its place, then its relocation
 * sections: each into a buffer (LDOPT_ACCESS_SEEK), or an entry at a time
 * (LDOPT_ACCESS_STREAM).
 */
static ModuleInfo_t *load_in_place(ModuleRequest *req, int fd, FileInfo_t *fi, int *memflags, int *result)
{
	LDfilefunc *functable;
	void *funcopt;
	IrxHead head;
	Elf32_Rel rel[4];           /* an entry, or a pair, of a relocation section */
	int oldstat;
	void *relbuf;
	void *tmpbuf;
	u_int *bss;
	Elf32_Shdr *sh;
	ModuleInfo_t *mi;
	int shsize;
	u_int maxrel;
	u_int type;
	int i, j, n, nrels;

	functable = req->functable;
	funcopt = req->funcopt;
	tmpbuf = NULL;
	if (seek_read(functable, funcopt, fd, 0, &head, sizeof(head), result) != 0)
		return NULL;
	CpuSuspendIntr(&oldstat);
	*memflags = alloc_module_memory(&head, fi, req->position, req->distaddr, req->distoffset, result);
	CpuResumeIntr(oldstat);
	if (*memflags == 0) {
		functable->close(funcopt, fd);
		return NULL;
	}
	bss = (u_int *)(fi->text_start + fi->text_size + fi->data_size);
	mi = (ModuleInfo_t *)fi->text_start - 1;
	shsize = head.ehdr.e_shentsize * head.ehdr.e_shnum;
	if (fi->type == EXEC_COFF) {
		functable->close(funcopt, fd);
		*result = KE_ILLEGAL_OBJECT;
		goto fail;
	}
	if (CheckThreadStack() < shsize + STACK_MARGIN) {
		functable->close(funcopt, fd);
		*result = KE_NO_MEMORY;
		goto fail;
	}
	sh = __builtin_alloca(shsize);
	if (seek_read(functable, funcopt, fd, head.phdr[1].p_offset, (void *)fi->text_start, head.phdr[1].p_filesz,
	        result)
	    != 0)
		goto fail;
	if (seek_read(functable, funcopt, fd, head.ehdr.e_shoff, sh, shsize, result) != 0)
		goto fail;
	if (fi->type == EXEC_ELF) {
		functable->close(funcopt, fd);
		goto done;
	}

	fi->entry += fi->text_start;
	fi->gp += fi->text_start;
	if ((u_int)fi->modinfo + 1 != 0)     /* -1: no module information */
		fi->modinfo = (ModuleInfo *)((u_int)fi->modinfo + fi->text_start);
	maxrel = 0;
	for (i = 1; i < head.ehdr.e_shnum; i++) {
		type = sh[i].sh_type;
		if ((type == SHT_REL || type == SHT_RELA) && maxrel < sh[i].sh_size)
			maxrel = sh[i].sh_size;
	}

	switch (req->access) {
	case LDOPT_ACCESS_SEEK:
		/* the relocations go in the bss, if it is large enough */
		if (fi->bss_size < maxrel) {
			relbuf = tmpbuf = AllocSysMemory(ALLOC_LAST, maxrel, NULL);
			if (relbuf == NULL) {
				functable->close(funcopt, fd);
				*result = KE_NO_MEMORY;
				goto fail;
			}
		} else {
			relbuf = bss;
		}
		for (i = 1; i < head.ehdr.e_shnum; i++) {
			if (sh[i].sh_type != SHT_REL)
				continue;
			if (seek_read(functable, funcopt, fd, sh[i].sh_offset, relbuf, sh[i].sh_size, result) != 0)
				goto fail;
			ApplyElfRelSection((void *)fi->text_start, relbuf, sh[i].sh_size / sh[i].sh_entsize,
			    sh[sh[i].sh_info].sh_addr, sh[sh[i].sh_info].sh_size);
		}
		functable->close(funcopt, fd);
		if (tmpbuf != NULL) {
			CpuSuspendIntr(&oldstat);
			FreeSysMemory(tmpbuf);
			CpuResumeIntr(oldstat);
		}
		break;
	case LDOPT_ACCESS_STREAM:
		if ((*result = functable->setBufSize(funcopt, fd, maxrel)) != 0)
			goto close_fail;
		for (i = 1; i < head.ehdr.e_shnum; i++) {
			if (sh[i].sh_type != SHT_REL)
				continue;
			if (seek_read(functable, funcopt, fd, sh[i].sh_offset, NULL, 0, result) != 0)
				goto fail;
			if ((*result = functable->beforeRead(funcopt, fd, sh[i].sh_size)) != 0)
				goto close_fail;
			n = sh[i].sh_size / sh[i].sh_entsize;
			/* an R_MIPS_HI16 goes with the R_MIPS_LO16 that follows it */
			for (j = 0; j < n; j += nrels) {
				nrels = 1;
				if (seek_read(functable, funcopt, fd, NO_SEEK, &rel[0], sizeof(Elf32_Rel), result) != 0)
					goto fail;
				if (ELF32_R_TYPE(rel[0].r_info) == R_MIPS_HI16) {
					nrels = 2; /* NOTE: bug: assumes a following LO16 */
					if (seek_read(functable, funcopt, fd, NO_SEEK, &rel[1], sizeof(Elf32_Rel),
					        result)
					    != 0)
						goto fail;
				}
				ApplyElfRelSection((void *)fi->text_start, rel, nrels, sh[sh[i].sh_info].sh_addr,
				    sh[sh[i].sh_info].sh_size);
			}
		}
		functable->close(funcopt, fd);
		break;
	}

done:
	if (fi->bss_size != 0)
		_wmemset(bss, 0, fi->bss_size);
	CopyModInfo(fi, mi);
	return mi;

close_fail:
	functable->close(funcopt, fd);
fail:
	CpuSuspendIntr(&oldstat);
	if (tmpbuf != NULL)
		FreeSysMemory(tmpbuf);
	if (mi != NULL)     /* redundant as written */
		free_module_memory(mi, *memflags);
	CpuResumeIntr(oldstat);
	return NULL;
}

/* Loads the module the request names from its file, and links it. */
static ModuleInfo_t *load_module_file(ModuleRequest *req, int *result)
{
	FileInfo_t fi;
	int size;
	int memflags;
	int oldstat;
	int fd;
	ModuleInfo_t *mi;

	*result = KE_ILLEGAL_OBJECT;
	if (req->name == NULL)
		return NULL;
	if (IsIllegalBootDevice(req->name))
		return NULL;
	fd = open_module_file(req->functable, req->funcopt, req->name, &size);
	if (fd < 0) {
		*result = fd;
		return NULL;
	}
	*result = KE_OK;
	mi = NULL;
	switch (req->access) {
	case LDOPT_ACCESS_WHOLE:
		mi = load_whole_file(req, fd, size, &fi, &memflags, result);
		break;
	case LDOPT_ACCESS_SEEK:
	case LDOPT_ACCESS_STREAM:
		mi = load_in_place(req, fd, &fi, &memflags, result);
		break;
	}
	if (mi == NULL)
		return NULL;
	CpuSuspendIntr(&oldstat);
	if (LinkLibraryEntries((void *)fi.text_start, fi.text_size) < 0) {
		free_module_memory(mi, memflags);
		*result = KE_LINKERR;
		CpuResumeIntr(oldstat);
		return NULL;
	}
	FlushIcache();
	mi->flags = memflags;
	RegisterModule(mi);
	CpuResumeIntr(oldstat);
	return mi;
}

/* Opens the file of a module; returns the descriptor, and its size in *size. */
static int open_module_file(LDfilefunc *functable, void *funcopt, const char *name, int *size)
{
	int fd;

	fd = ld_open(functable, funcopt, name, O_RDONLY);
	if (fd < 0)
		return KE_NOFILE;
	if ((*size = functable->getfsize(funcopt, fd)) <= 0) {
		close(fd); /* NOTE: bug: bypasses the file provider's close callback */
		return KE_FILEERR;
	}
	return fd;
}

/* Reads a whole file into memory taken at position; the file is closed. */
static void *read_whole_file(LDfilefunc *functable, void *funcopt, int fd, int *result, int size, int position)
{
	void *buf;
	int oldstat;

	*result = KE_OK;
	CpuSuspendIntr(&oldstat);
	buf = AllocSysMemory(position, size, NULL);
	CpuResumeIntr(oldstat);
	if (buf == NULL) {
		*result = KE_NO_MEMORY;
		functable->close(funcopt, fd);
		return NULL;
	}
	if (seek_read(functable, funcopt, fd, 0, buf, size, result) != 0) {
		CpuSuspendIntr(&oldstat);
		FreeSysMemory(buf);
		CpuResumeIntr(oldstat);
		return NULL;
	}
	functable->close(funcopt, fd);
	return buf;
}

/*
 * Reads size bytes at offset: no seek if offset is negative (NO_SEEK), no
 * read if size is 0. On an error the file is closed.
 */
static int seek_read(LDfilefunc *functable, void *funcopt, int fd, int offset, void *buf, int size, int *result)
{
	if ((offset < 0 || functable->lseek(funcopt, fd, offset, SEEK_SET) >= 0)
	    && (size <= 0 || functable->read(funcopt, fd, buf, size) == size))
		return 0;
	functable->close(funcopt, fd);
	*result = KE_FILEERR;
	return -1;
}

/* Loads the module whose image is in memory, and links it. */
static ModuleInfo_t *load_module_buffer(void *buffer, int position, void *distaddr, int distoffset, int *result)
{
	FileInfo_t fi;
	int memflags;
	ModuleInfo_t *mi;
	int oldstat;
	int ret;

	CpuSuspendIntr(&oldstat);
	memflags = alloc_module_memory(buffer, &fi, position, distaddr, distoffset, result);
	if (memflags == 0) {
		CpuResumeIntr(oldstat);
		return NULL;
	}
	LoadExecutableObject(buffer, &fi);
	ret = LinkLibraryEntries((void *)fi.text_start, fi.text_size);
	mi = (ModuleInfo_t *)fi.text_start - 1;
	if (ret < 0) {
		free_module_memory(mi, memflags);
		*result = KE_LINKERR;
		CpuResumeIntr(oldstat);
		return NULL;
	}
	FlushIcache();
	mi->flags = memflags;
	RegisterModule(mi);
	CpuResumeIntr(oldstat);
	return mi;
}

/* Whether the first or the last of the size bytes at addr lies in the block: only those two are tested. */
static int blocks_overlap(u_int addr, int size, u_int block, int block_size)
{
	if (addr >= block && addr < block + block_size)
		return 1;
	addr = addr + size - 1; /* NOTE: bug: misses a block entirely inside the new range */
	if (addr >= block && addr < block + block_size)
		return 1;
	return 0;
}

/*
 * Takes the place of a module in an area of AllocLoadMemory(): at offset, or
 * after the last block.
 */
static void *alloc_from_load_memory(FileInfo_t *fi, void *area, int offset, int *result)
{
	LoadMemory *mem = area;
	LoadBlock *next, *prev, *block, *p;
	int size;

	size = fi->memsize + sizeof(LoadBlock) + sizeof(ModuleInfo_t);
	if (offset == LDOPT_OFFSET_NEXT) {
		next = &mem->blocks;
		prev = (LoadBlock *)next->link.prev;
		block = (LoadBlock *)((char *)prev + prev->size);
	} else {
		if (offset < sizeof(LoadMemory) || (offset & (LOAD_BLOCK_ALIGN - 1)) != 0) {
			*result = KE_ILLEGAL_OFFSET;
			return NULL;
		}
		block = (LoadBlock *)((char *)mem + offset);
		/* next: the first block above the new one, or the head */
		next = (LoadBlock *)mem->blocks.link.next;
		for (p = next; p != &mem->blocks; p = next) {
			if (block < next)
				break;
			next = (LoadBlock *)p->link.next;
		}
		prev = (LoadBlock *)next->link.prev;
	}
	if (blocks_overlap((u_int)block, size, (u_int)prev, prev->size)
	    || blocks_overlap((u_int)block, size, (u_int)next, next->size)) {
		*result = KE_MEMINUSE;
		return NULL;
	}
	list_insert(&next->link, &block->link); /* NOTE: bug: the new block can extend past the area */
	block->size = size;
	return block + 1;
}

/*
 * Takes the memory of a module: at its address for an executable, and for
 * a relocatable one where the request asks. Returns the flags of the module,
 * or 0 with an error in *result.
 */
static int alloc_module_memory(void *image, FileInfo_t *fi, int position, void *distaddr, int distoffset, int *result)
{
	u_int top;
	int memflags = MSTF_LOADED;

	switch (ProbeExecutableObject(image, fi)) {
	case EXEC_COFF:
	case EXEC_ELF:
		top = PHYS(BLOCK_TOP(fi->text_start - sizeof(ModuleInfo_t)));
		if (AllocSysMemory(ALLOC_ADDRESS, fi->memsize + fi->text_start - top, (void *)top) == NULL) {
			/* Free blocks have bit 31 set. Beyond memory, the query returns -1. */
			if ((int)QueryBlockTopAddress((void *)top) > 0)
				*result = KE_MEMINUSE;
			else
				*result = KE_NO_MEMORY;
			return 0;
		}
		break;
	case EXEC_IRX:
		if (position != ALLOC_ADDRESS) {
			fi->text_start = (u_int)AllocSysMemory(position, fi->memsize + sizeof(ModuleInfo_t), NULL);
		} else if (distoffset == 0) {
			fi->text_start =
			    (u_int)AllocSysMemory(ALLOC_ADDRESS, fi->memsize + sizeof(ModuleInfo_t), distaddr);
		} else if (check_load_memory(distaddr) == KE_OK) {
			fi->text_start = (u_int)alloc_from_load_memory(fi, distaddr, distoffset, result);
			if (fi->text_start == 0)
				return 0;
			memflags = MSTF_LOADED | MSTF_NOSYSALLOC;
		} else {
			fi->text_start = 0;     /* not an area of AllocLoadMemory() */
		}
		if (fi->text_start == 0) {
			*result = KE_NO_MEMORY;
			return 0;
		}
		fi->text_start += sizeof(ModuleInfo_t);
		break;
	default:
		*result = KE_ILLEGAL_OBJECT;
		return 0;
	}
	return memflags;
}

static void free_module_memory(ModuleInfo_t *mi, int memflags)
{
	if (!(memflags & MSTF_NOSYSALLOC))
		FreeSysMemory((void *)BLOCK_TOP((u_int)mi));
	else
		list_remove(&((LoadBlock *)mi - 1)->link);
}

static int ld_open(LDfilefunc *functable, void *funcopt, const char *name, int flags)
{
	int fd;

	functable->beforeOpen(funcopt, name, flags);
	fd = open(name, flags);
	functable->afterOpen(funcopt, fd);
	return fd;
}

static int ioman_before_open(void *opt, const char *filename, int flag)
{
	return 0;
}

static int ioman_after_open(void *opt, int fd)
{
	return 0;
}

static int ioman_close(void *opt, int fd)
{
	return close(fd);
}

static int ioman_set_buf_size(void *opt, int fd, int nbyte)
{
	return 0;
}

static int ioman_before_read(void *opt, int fd, int nbyte)
{
	return 0;
}

static int ioman_read(void *opt, int fd, void *buf, int nbyte)
{
	return read(fd, buf, nbyte);
}

static int ioman_lseek(void *opt, int fd, long offset, int whence)
{
	return lseek(fd, offset, whence);
}

static int ioman_getfsize(void *opt, int fd)
{
	int size;

	size = lseek(fd, 0, SEEK_END);
	if (size >= 0)
		lseek(fd, 0, SEEK_SET);
	return size;
}

/* Overwrites the spaces at s with '\0'; returns the first character after them. */
static char *cut_spaces(char *s)
{
	while (*s == ' ' || *s == '\t' || *s == '\n')
		*s++ = '\0';
	return s;
}

static char *skip_word(char *s)
{
	while (*s != '\0' && *s != ' ' && *s != '\t' && *s != '\n')
		s++;
	return s;
}

/* Splits the command line s, in place, into at most max words. */
static void split_args(char *s, int *argc, char **argv, int max)
{
	int n;

	s = cut_spaces(s);
	n = 0;
	while (*s != '\0' && n < max) {
		*argv++ = s;
		s = skip_word(s);
		n++;
		if (*s == '\0')
			break;
		*s = '\0';
		s = cut_spaces(s + 1);
	}
	*argc = n;
}

void SetSecrmanCallbacks(SecrCardBootFile_t card, SecrDiskBootFile_t disk, SetLoadfileCallbacks_t loadfile)
{
	modload.secr_card_boot_file = card;
	modload.secr_disk_boot_file = disk;
	modload.set_loadfile_callbacks = loadfile;
}

void SetCheckKelfPathCallback(CheckKelfPath_t func)
{
	modload.check_kelf_path = func;
}

void GetLoadfileCallbacks(CheckKelfPath_t *check, SetLoadfileCallbacks_t *loadfile)
{
	*check = modload.check_kelf_path;
	*loadfile = modload.set_loadfile_callbacks;
}
