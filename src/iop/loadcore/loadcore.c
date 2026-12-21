/*
 * LOADCORE: the IOP's module loader. It starts the modules of the boot image,
 * keeps the lists of libraries and modules, links the import tables of the
 * modules to the libraries, and keeps the boot parameters.
 */

#include <types.h>
#include <kerror.h>
#include <sysmem.h>
#include <iopregs.h>
#include "lcpriv.h"

ModuleInfo Module = { "Module_Manager", 0x0202 };

static char __ps2_libinfo__[16] = "PsIIloadcore2340"; /* unused, but part of the layout */

extern struct _iop_library _exp_loadcore;
extern char _ftext[], _etext[], _end[];

/* the room for the boot parameters, in words, and the zero word that ends them */
#define BOOTMODE_WORDS  16

/* A reboot entry holds the handler address and priority, followed by its gp. */
#define REBOOT_PRIO_MASK    3
#define REBOOT_HANDLER(p)   ((RebootNotifyHandler)((p) & ~REBOOT_PRIO_MASK))
#define REBOOT_ENTRY_WORDS  2

#define LIB_MAJOR(ver)      ((ver) >> 8)
#define LIB_MINOR(ver)      ((ver) & 0xff)

#define BOOTMODE_HEADER(id, len, value) (((len) << 24) | ((id) << 16) | ((value) & 0xffff))

/* A directive encodes a load address n as (n << 2) | 1. */
#define BOOT_DIRECTIVE  1
#define BOOT_OP_MASK    0xf
#define BOOT_SET_ADDR   1

static lc_internals_t internals;
u_int bootmodes[BOOTMODE_WORDS + 1];

/* where the boot parameters start and end, for the modules of the boot image */
#define BOOTMODE_START  (*(u_int **)0x3f0)
#define BOOTMODE_END    (*(u_int **)0x3f4)

/* the stack of the loader, which the start of its code fills with a pattern */
#define LOADER_STACK    0xe00
#define STACK_FILL      0x11111111

static int IsSameLibrary(struct _iop_library *a, struct _iop_library *b);
static int compLibMinVersion_major(struct _iop_library *a, struct _iop_library *b);
static int compLibMinVersion_minor(struct _iop_library *a, struct _iop_library *b);
static int IsLibraryCompliant(struct _iop_library *lib, libcaller *imp);
static int compLibMinVersion_major_1(struct _iop_library *lib, libcaller *imp);
static void cleanStub(libcaller *imp);
static int CheckCallerStub(libcaller *imp);
static int aLinkLibEntries(libcaller *imp);
static int aLinkClient(libcaller *imp, struct _iop_library *lib);
static int aUnLinkLibEntries(struct _iop_library *lib, libcaller *imp);
static void lc_memset32(u_int *p, u_int *end, u_int val);
static int lc_strlen(const char *s);
static void *lc_memmove(void *dst, const void *src, int n);

/*
 * Runs on the stack the reset code set up, before any library is linked:
 * registers SYSMEM and LOADCORE, then loads and starts each module of the
 * boot image, then calls the reboot handlers the modules added.
 */
void loadcore_start(boot_params *bp)
{
	FileInfo_t fi;
	boot_params params;
	int i;
	ModuleInfo_t *sysmem, *lc, *mi;
	u_int *stack, *bottom;
	u_int *bm;
	char *cmd;
	int len, size;
	void **moddata;
	u_int *handlers, *p;
	void *addr;
	int ret;
	u_int top;

	params.memsize = bp->memsize;
	params.bootmode = bp->bootmode;
	params.command = bp->command;
	params.start = bp->start;
	params.ioprp = bp->ioprp;
	params.ioprp_size = bp->ioprp_size;
	params.nmodules = bp->nmodules;
	params.moddata = bp->moddata;
	internals.let_prev = params.start;
	internals.let_next = params.start;
	BOOTMODE_START = bootmodes;
	BOOTMODE_END = bootmodes;
	internals.let_next->next = NULL;
	internals.mda_next = NULL;
	/* SYSMEM and LOADCORE are modules 1 and 2 */
	internals.module_count = 2;
	internals.mda_prev = NULL;
	internals.module_index = 3;
	for (i = 0; i < BOOTMODE_WORDS + 1; i++)
		bootmodes[i] = 0;
	i = BOOTMODE_HEADER(BOOT_MODE_RESET, 0, params.bootmode);
	RegisterBootMode((bootmode_t *)&i);

	/* their records, before SYSMEM's export table and before LOADCORE's text */
	internals.image_info = sysmem = (ModuleInfo_t *)internals.let_prev - 1;
	sysmem->id = 1;
	sysmem->flags = MSTF_RESIDENT;
	lc = (ModuleInfo_t *)_ftext - 1;
	sysmem->next = lc;
	lc->id = 2;
	lc->flags = MSTF_RESIDENT;
	LinkLibraryEntries(_ftext, _etext - _ftext);
	RegisterLibraryEntries(&_exp_loadcore);
	AllocSysMemory(ALLOC_ADDRESS, (int)_end - BLOCK_TOP((int)lc), (void *)PHYS(BLOCK_TOP((int)lc)));
	if (params.ioprp)
		params.ioprp = AllocSysMemory(ALLOC_ADDRESS, params.ioprp_size, params.ioprp);

	/* the loader's stack, up to the end of the memory */
	stack = __builtin_alloca(16);
	bottom = stack - LOADER_STACK / 4;
	bottom = (u_int *)PHYS((u_int)bottom & ~(SYSMEM_BLOCK - 1));
	lc_memset32(bottom, stack, STACK_FILL);
	if ((u_int)bottom < QueryMemSize())
		AllocSysMemory(ALLOC_ADDRESS, QueryMemSize() - (u_int)bottom, bottom);

	/* the copies the modules read stay on the stack */
	if (params.command) {
		len = lc_strlen(params.command) + 1;
		bm = __builtin_alloca(len + 8);
		cmd = (char *)&bm[2];
		lc_memmove(cmd, params.command, len);
		params.command = cmd;
		bm[0] = BOOTMODE_HEADER(BOOT_MODE_CMD, 1, 0);
		bm[1] = (u_int)cmd;
		RegisterBootMode((bootmode_t *)bm);
	} else
		len = 0;    /* redundant as written */
	size = (params.nmodules + 1) * sizeof(void *);
	moddata = __builtin_alloca(size);
	lc_memmove(moddata, params.moddata, size);
	params.moddata = moddata;
	/* the reboot handlers, two words each: room for one per module */
	handlers = __builtin_alloca(params.nmodules * REBOOT_ENTRY_WORDS * sizeof(u_int));
	internals.reboot_handlers = handlers;
	handlers[0] = 0;

	/* After SYSMEM and LOADCORE each word is an image address or a directive for the next image. */
	i = -1;
	addr = NULL;
	p = (u_int *)moddata + 2;
	while (*p) {
		if (*p & BOOT_DIRECTIVE) {
			if ((*p & BOOT_OP_MASK) == BOOT_SET_ADDR)
				addr = (void *)(*p >> 2);
			p++;
			continue;
		}
		i = (i + 1) & 0xf;     /* redundant as written */
		switch (ProbeExecutableObject((void *)*p, &fi)) {
		case EXEC_COFF:
		case EXEC_ELF:
			top = PHYS(BLOCK_TOP(fi.text_start - MODINFO_SIZE));
			if (!AllocSysMemory(ALLOC_ADDRESS, fi.memsize + fi.text_start - top, (void *)top))
				goto hang;
			break;
		case EXEC_COFF_REL:
		case EXEC_IRX:
			if (addr == NULL)
				fi.text_start = (u_int)AllocSysMemory(ALLOC_FIRST, fi.memsize + MODINFO_SIZE, NULL);
			else
				fi.text_start = (u_int)AllocSysMemory(ALLOC_ADDRESS, fi.memsize + MODINFO_SIZE, addr);
			if (!fi.text_start)
				goto hang;
			fi.text_start += MODINFO_SIZE;
			break;
		default:
			goto hang;
		}
		LoadExecutableObject((void *)*p, &fi);
		ret = LinkLibraryEntries((void *)fi.text_start, fi.text_size);
		if (ret != 0) {
			FreeSysMemory((void *)BLOCK_TOP(fi.text_start - MODINFO_SIZE));
		} else {
			FlushIcache();
			SetGP(fi.gp);
			ret = ((int (*)(int, char **, void **, int))fi.entry)(0, NULL, (void **)p, 0);
			/* bits 0-1: the result of start(); the others: a reboot handler */
			if (MODULE_END_CODE(ret) == NO_RESIDENT_END) {
				UnLinkLibraryEntries((void *)fi.text_start, fi.text_size);
				FreeSysMemory((void *)BLOCK_TOP(fi.text_start - MODINFO_SIZE));
			} else {
				mi = (ModuleInfo_t *)(fi.text_start - MODINFO_SIZE);
				RegisterModule(mi);
				mi->flags = MSTF_RESIDENT;
				if (MODULE_END_CODE(ret) == REMOVABLE_RESIDENT_END)
					mi->flags = MSTF_RESIDENT | MSTF_REMOVABLE;
				/* a handler a module returns runs with those of priority 2, before the last ones */
				if (MODULE_HANDLER(ret))
					AddRebootNotifyHandler((void *)MODULE_HANDLER(ret), REBOOT_PRIO_DEFAULT, NULL);
			}
		}
		p++;
		addr = NULL;
	}
	if (params.ioprp)
		FreeSysMemory(params.ioprp);

	/* Trim the list after the last priority-3 entry before running that priority. */
	for (i = 0; i <= REBOOT_PRIO_LAST; i++) {
		if (i == REBOOT_PRIO_LAST)
			internals.reboot_handlers = NULL;
		for (p = handlers; *p; p += REBOOT_ENTRY_WORDS) {
			if ((*p & REBOOT_PRIO_MASK) == i) {
				SetGP(p[1]);
				if (i == REBOOT_PRIO_LAST)
					(REBOOT_HANDLER(*p))(p + REBOOT_ENTRY_WORDS, 1);
				else
					(REBOOT_HANDLER(*p))(handlers, 1);
			}
		}
		if (i == REBOOT_PRIO_DEFAULT) {
			while (handlers < p) {
				p -= REBOOT_ENTRY_WORDS;
				if ((*p & REBOOT_PRIO_MASK) == REBOOT_PRIO_LAST)
					break;
				*p = 0;
			}
		}
	}

	/* A module failed to load or no reboot handler took control. */
hang:
	for (;;)
		*(volatile u_char *)0x80000000 = 2;
}

/* The second entry of the library; it does nothing. */
void loadcore_reinit(void)
{}

/* Appends a block of boot parameters, as long as there is room. */
void RegisterBootMode(bootmode_t *b)
{
	u_int *dst = BOOTMODE_END;
	u_int *src = (u_int *)b;
	int n = b->len + 1;
	int i;

	if (dst + n <= &bootmodes[BOOTMODE_WORDS]) {
		for (i = 0; i < n; i++)
			*dst++ = *src++;
		*dst = 0;
		BOOTMODE_END = dst;
	}
}

bootmode_t *QueryBootMode(int mode)
{
	bootmode_t *b;

	for (b = (bootmode_t *)BOOTMODE_START; *(u_int *)b; b = (bootmode_t *)((u_int *)b + (b->len + 1))) {
		if (mode == b->id)
			return b;
	}
	return NULL;
}

/*
 * Queues func with its gp and returns 1. Once the last priority begins,
 * calls func immediately and returns 0.
 */
int AddRebootNotifyHandler(RebootNotifyHandler func, int priority, int *stat)
{
	int next = 1;
	u_int gp;
	int ret;

	if (internals.reboot_handlers == NULL) {
		ret = func(&next, 0);
		if (stat)
			*stat = ret;
		return 0;
	}
	gp = GetGP();
	internals.reboot_handlers[0] = (u_int)func + (priority & REBOOT_PRIO_MASK);
	internals.reboot_handlers[1] = gp;
	internals.reboot_handlers[REBOOT_ENTRY_WORDS] = 0; /* NOTE: bug: no room for the terminator at capacity */
	internals.reboot_handlers += REBOOT_ENTRY_WORDS;
	return 1;
}

/* Inserts a module in the list, by address, and gives it the next id. */
void RegisterModule(ModuleInfo_t *mi)
{
	ModuleInfo_t *p = (ModuleInfo_t *)&internals.image_info;

	while (p->next && p->next < mi)
		p = p->next;
	mi->next = p->next;
	p->next = mi;
	mi->id = internals.module_index++;
	internals.module_count++;
}

void ReleaseModule(ModuleInfo_t *mi)
{
	ModuleInfo_t *p;

	if (mi == NULL)
		return;
	for (p = (ModuleInfo_t *)&internals.image_info; p->next; p = p->next) {
		if (p->next == mi) {
			p->next = mi->next;
			internals.module_count--;
			return;
		}
	}
}

ModuleInfo_t *SearchModuleCBByAddr(void *addr)
{
	ModuleInfo_t *mi;

	for (mi = internals.image_info; mi; mi = mi->next) {
		if ((u_int)addr >= mi->text_start
		    && (u_int)addr < mi->text_start + mi->text_size + mi->data_size + mi->bss_size)
			return mi;
	}
	return NULL;
}

/*
 * Registers a library. A newer minor version takes over the import tables of
 * the registered one, except those that stay linked; the tables waiting for
 * it are linked too.
 */
int RegisterLibraryEntries(struct _iop_library *lib)
{
	struct _iop_library *p;
	libcaller *c, *next, **link;
	libcaller *clients;

	if (lib == NULL || lib->next != (struct _iop_library *)EXPORT_MAGIC)
		return KE_ILLEGAL_LIBRARY;
	clients = NULL;
	for (p = internals.let_next; p; p = p->next) {
		if (IsSameLibrary(lib, p) && compLibMinVersion_major(lib, p) == 0) {
			if (compLibMinVersion_minor(lib, p) <= 0)
				return KE_LIBRARY_FOUND;
			link = &p->client;
			c = p->client;
			p->client = NULL;
			while (c) {
				next = c->client;
				if (!(c->flags & IMP_LOCKED)) {
					c->client = clients;
					clients = c;
				} else {
					*link = c;
					link = &c->client;
					c->client = NULL;
				}
				c = next;
			}
		}
	}
	c = (libcaller *)&internals.mda_next;
	while (c->client) {
		if (IsLibraryCompliant(lib, c->client) && compLibMinVersion_major_1(lib, c->client) == 0) {
			next = c->client->client;
			c->client->client = clients;
			clients = c->client;
			c->client = next;
		} else {
			c = c->client;
		}
	}
	lib->client = NULL;
	while (clients) {
		next = clients->client;
		aLinkClient(clients, lib);
		clients->client = lib->client;
		lib->client = clients;
		clients = next;
	}
	lib->flags &= ~LIB_NOAUTOLINK;
	lib->next = internals.let_next;
	internals.let_next = lib;
	FlushIcache();
	return KE_OK;
}

int RegisterNonAutoLinkEntries(struct _iop_library *lib)
{
	if (lib == NULL || lib->next != (struct _iop_library *)EXPORT_MAGIC)
		return KE_ILLEGAL_LIBRARY;
	lib->flags |= LIB_NOAUTOLINK;
	lib->next = internals.let_next;
	internals.let_next = lib;
	FlushIcache();
	return KE_OK;
}

int ReleaseLibraryEntries(struct _iop_library *lib)
{
	char name[9];   /* unused, but part of the layout */
	struct _iop_library *p;

	for (p = (struct _iop_library *)&internals; p->next; p = p->next)
		if (p->next == lib)
			break;
	if (p->next == lib) {
		if (lib->client)
			return KE_LIBRARY_INUSE;
		lib->client = NULL; /* redundant as written */
		p->next = lib->next;
		lib->next = (struct _iop_library *)EXPORT_MAGIC;
	} else
		return KE_LIBRARY_NOTFOUND;
	return KE_OK;
}

void *QueryLibraryEntryTable(libcaller *imp)
{
	struct _iop_library *p;

	for (p = internals.let_next; p; p = p->next) {
		if (IsLibraryCompliant(p, imp) && compLibMinVersion_major_1(p, imp) == 0)
			return p->entry;
	}
	return NULL;
}

/* Links the import tables found in the size bytes at addr; on a failure unlinks them all. */
int LinkLibraryEntries(void *addr, int size)
{
	u_int *p;
	int n;
	libcaller *imp;

	for (n = (u_int)size >> 2, p = addr; n > 0; n--, p++) {
		imp = (libcaller *)p;
		if (imp->magic == IMPORT_MAGIC && CheckCallerStub(imp) && (imp->flags & IMP_STATE) == 0) {
			if (aLinkLibEntries(imp)) {
				UnLinkLibraryEntries(addr, size);
				return KE_ERROR;
			}
		}
	}
	return KE_OK;
}

/* Unlinks the import tables in the size bytes at addr, and releases the libraries there. */
int UnLinkLibraryEntries(void *addr, int size)
{
	struct _iop_library *lib;
	libcaller *c, *next;
	void *end = (u_int *)addr + ((u_int)size >> 2);

	for (lib = internals.let_next; lib; lib = lib->next) {
		for (c = lib->client; c; c = c->client) {
			if ((void *)c >= addr && (void *)c < end) {
				if (aUnLinkLibEntries(lib, c))    /* NOTE: bug: unlinking a non-head ends the loop */
					return KE_ERROR;
				c->flags &= ~IMP_STATE;
				cleanStub(c);
			}
		}
		if ((void *)lib >= addr && (void *)lib < end)
			ReleaseLibraryEntries(lib);     /* NOTE: bug: the loop follows EXPORT_MAGIC on success */
	}
	c = (libcaller *)&internals.mda_next;
	while (c->client) {
		if ((void *)c->client >= addr && (void *)c->client < end) {
			c->client->flags &= ~IMP_STATE;
			cleanStub(c->client);
			next = c->client->client;
			c->client->client = NULL;
			c->client = next;
		} else {
			c = c->client;
		}
	}
	return KE_OK;
}

lc_internals_t *GetLoadcoreInternalData(void)
{
	return &internals;
}

void LockLibraryClient(libcaller *imp)
{
	imp->flags |= IMP_LOCKED;
}

void UnLockLibraryClient(libcaller *imp)
{
	imp->flags &= ~IMP_LOCKED;
}

int SetRebootTimeLibraryHandlingMode(struct _iop_library *lib, int mode)
{
	struct _iop_library *p;

	if (lib == NULL)
		return KE_ILLEGAL_LIBRARY;
	for (p = (struct _iop_library *)&internals; p->next && p->next != lib; p = p->next)
		;
	if (p->next != lib && lib->next != (struct _iop_library *)EXPORT_MAGIC)
		return KE_LIBRARY_NOTFOUND;
	lib->flags = (lib->flags & ~LIB_REBOOTMODE) | (mode & LIB_REBOOTMODE);
	return KE_OK;
}

static int IsSameLibrary(struct _iop_library *a, struct _iop_library *b)
{
	return a->name[0] == b->name[0] && a->name[1] == b->name[1];
}

static int compLibMinVersion_major(struct _iop_library *a, struct _iop_library *b)
{
	return LIB_MAJOR(a->version) - LIB_MAJOR(b->version);
}

static int compLibMinVersion_minor(struct _iop_library *a, struct _iop_library *b)
{
	return LIB_MINOR(a->version) - LIB_MINOR(b->version);
}

static int IsLibraryCompliant(struct _iop_library *lib, libcaller *imp)
{
	return imp->name.words[0] == lib->name[0] && imp->name.words[1] == lib->name[1];
}

static int compLibMinVersion_major_1(struct _iop_library *lib, libcaller *imp)
{
	return LIB_MAJOR(lib->version) - LIB_MAJOR(imp->version);
}

/* Turns the stubs back into returns. */
static void cleanStub(libcaller *imp)
{
	u_int *p = imp->stubs;

	while (p[0] && STUB_OPCODE(p[1]) == OP_ADDIU) {
		p[0] = JR_RA;
		p += 2;
	}
}

/* Checks that the stubs of an import table are well formed and that there is one at least. */
static int CheckCallerStub(libcaller *imp)
{
	u_int *p;

	if (imp->magic != IMPORT_MAGIC)
		return 0;
	p = imp->stubs;
	while (p[0]) {
		if (STUB_OPCODE(p[1]) != OP_ADDIU)
			return 0;
		if (p[0] != JR_RA && STUB_OPCODE(p[0]) != OP_J)
			return 0;
		p += 2;
	}
	return p[1] == 0 && imp->stubs < p;
}

static int aLinkLibEntries(libcaller *imp)
{
	struct _iop_library *lib;

	for (lib = internals.let_next; lib; lib = lib->next) {
		if (!(lib->flags & LIB_NOAUTOLINK) && IsLibraryCompliant(lib, imp)
		    && compLibMinVersion_major_1(lib, imp) == 0) {
			aLinkClient(imp, lib);
			imp->client = lib->client;
			lib->client = imp;
			FlushIcache();
			return KE_OK;
		}
	}
	return KE_ERROR;
}

/* Turns each stub into a jump to the export of its index, or into a return past the last one. */
static int aLinkClient(libcaller *imp, struct _iop_library *lib)
{
	u_int *p = imp->stubs;
	void **e;
	u_int n = 0;
	u_int index;

	for (e = lib->entry; e[n]; n++)
		;
	while (p[0] && STUB_OPCODE(p[1]) == OP_ADDIU) {
		index = p[1] & MIPS_IMM_MASK;
		if (index < n)
			p[0] = STUB_JUMP(e[index]);
		else
			p[0] = JR_RA;
		p += 2;
	}
	imp->flags = (imp->flags & ~IMP_PENDING) | IMP_LINKED;
	return 0;
}

static int aUnLinkLibEntries(struct _iop_library *lib, libcaller *imp)
{
	libcaller *p;

	if (lib->client == imp) {
		lib->client = imp->client;
		return KE_OK;
	}
	for (p = lib->client; p->client; p = p->client) {
		if (p->client == imp) {
			p->client = imp->client;
			imp->client = NULL;
			return KE_OK;
		}
	}
	return KE_ERROR;
}

static void lc_memset32(u_int *p, u_int *end, u_int val)
{
	do {
		*p++ = val;
	} while (p < end);
}

static int lc_strlen(const char *s)
{
	int n = 0;

	if (s == NULL)
		return 0;
	while (*s++)
		n++;
	return n;
}

static void *lc_memmove(void *dst, const void *src, int n)
{
	char *d = dst;
	const char *s = src;

	if (dst == NULL)
		return NULL;
	if (d >= s) {
		while (--n >= 0)
			d[n] = s[n];
	} else {
		for (; n > 0; n--)
			*d++ = *s++;
	}
	return dst;
}
