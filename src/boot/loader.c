/*
 * Loading of the kernel image in a thread of its own, while the menu runs:
 * reading, inflating, and the state the menu polls.
 */

#include <stdio.h>
#include <string.h>
#include <eekernel.h>
#include "osd.h"
#include "dbg.h"
#include "cpu.h"
#include "fs/fio.h"
#include "ui/msg.h"
#include "zlib/zlib.h"
#include "auth/encpack.h"

#ifdef LD_DEBUG
#define DPRINTF(args)   dbg_printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

/* the message the menu shows when loading fails */
#define LD_ERROR(ld, args...) \
    do { msg_format((ld)->msg, sizeof((ld)->msg), (ld)->lang, args); } while (0)

/* a change of what the menu and the loader thread share: the state and
   the progress */
#define LD_SET(ld, field, v) \
    do { (ld)->field = (v); } while (0)
#define LD_SET_STATE(ld, s)     LD_SET(ld, state, s)

/* the cached kernel segment, where the kernel runs */
#define KSEG0_BASE      0x80000000
#define KSEG0(a)        ((a) | KSEG0_BASE)

struct sbios_header {
	unsigned int entry;
	unsigned int magic;     /* "PS2b" */
	unsigned int subaddr;   /* the IOP's SIF command address */
	unsigned int machtype;
};

/* where the kernel address a is in the image buffer */
#define LD_ADDR(ld, a)  ((char *)(((a) & ~KSEG0_BASE) + (ld)->base))

#define INITRD_MAGIC    0x494e5244      /* "INRD" */
struct initrd_header {
	unsigned int magic;
	unsigned int size;
};

#define PAGE_SIZE       0x1000

typedef struct {
	unsigned char e_ident[16];
	unsigned short e_type;
	unsigned short e_machine;
	unsigned int e_version;
	unsigned int e_entry;
	unsigned int e_phoff;
	unsigned int e_shoff;
	unsigned int e_flags;
	unsigned short e_ehsize;
	unsigned short e_phentsize;
	unsigned short e_phnum;
	unsigned short e_shentsize;
	unsigned short e_shnum;
	unsigned short e_shstrndx;
} Elf32_Ehdr;

typedef struct {
	unsigned int p_type;
	unsigned int p_offset;
	unsigned int p_vaddr;
	unsigned int p_paddr;
	unsigned int p_filesz;
	unsigned int p_memsz;
	unsigned int p_flags;
	unsigned int p_align;
} Elf32_Phdr;

typedef struct {
	unsigned int sh_name;
	unsigned int sh_type;
	unsigned int sh_flags;
	unsigned int sh_addr;
	unsigned int sh_offset;
	unsigned int sh_size;
	unsigned int sh_link;
	unsigned int sh_info;
	unsigned int sh_addralign;
	unsigned int sh_entsize;
} Elf32_Shdr;

#define SHT_NOBITS  8
#define SHF_ALLOC   2

void ld_thread(void *arg);
static int ld_read(struct loader *ld, FIO *fp, char *buf, int len);
#ifdef LD_DEBUG
int ld_crc_check(struct loader *ld, gzFile gz);
static char ld_buf[0x1000];     /* for ld_crc_check() */
#endif
unsigned int ld_load_elf(struct loader *ld, gzFile gz);
int ld_load_initrd(struct loader *ld, FIO *fp);

extern char _gp[];

#define LD_MAX_HDRS     20      /* NOTE: bug: the counts of the file are not checked against it */

static Elf32_Ehdr ld_ehdr;
static Elf32_Shdr ld_shdr[LD_MAX_HDRS];
static Elf32_Phdr ld_phdr[LD_MAX_HDRS];
char elf_magic[4] = { 0x7f, 'E', 'L', 'F' };
extern char ld_stub[], ld_stub_end[];  /* ldstub.s, copied to boot_header.code */
extern char _stack[], _stack_size[];

/* Sets up a loader: its memory from buf, cleared, and the thread that
   will read the kernel into it. */
int ld_create(struct loader *ld, int prio, void *stack, int stack_size, int lang,
    int (*prepare)(void *arg, char *msg, int size), void *arg, char *buf, int size)
{
	struct ThreadParam tp;
	struct SemaParam sp;

	DPRINTF(("ld_create\n"));
	memset(buf, 0, size);
	memset(ld, 0, sizeof(*ld));
	ld->base = (unsigned int)buf;
	ld->thid = ld->sema = ld->done_sema = -1;
	ld->total = 0;     /* redundant as written */
	ld->loaded = 0;    /* redundant as written */
	ld->heap = buf;
	ld->heap_end = buf + size;
	ld->stack = stack;
	ld->stack_size = stack_size;
	ld->prepare = prepare;
	ld->arg = arg;
	ld->lang = lang;
	sp.initCount = 1;
	sp.maxCount = 1;
	sp.option = 0;
	ld->sema = CreateSema(&sp);
	if (ld->sema < 0) {
		goto fail;
	}
	sp.initCount = 0;
	sp.maxCount = 1;
	ld->done_sema = CreateSema(&sp);
	if (ld->done_sema < 0) {
		goto fail;
	}
	tp.entry = ld_thread;
	tp.stack = (void *)(((int)ld->stack + EE_QUADWORD_SIZE - 1) & ~(EE_QUADWORD_SIZE - 1));
	tp.stackSize = ld->stack_size - EE_QUADWORD_SIZE;
	tp.gpReg = _gp;
	tp.initPriority = prio;
	tp.option = (u_int)ld;
	ld->thid = CreateThread(&tp);
	if (ld->thid < 0) {
		goto fail;
	}
	LD_SET_STATE(ld, LD_READY);
	return 0;

fail:
	LD_SET_STATE(ld, LD_FAILED);
	LD_ERROR(ld, TXT_LOADER_INIT);
	ld_cleanup(ld);
	return -1;
}

/* Waits out a pending stop and reuses an already loaded kernel and initrd
   if both names are unchanged. */
int ld_start(struct loader *ld, const char *kernel, const char *initrd)
{
	int ret;

	if (WaitSema(ld->sema) < -1) {
		return -1;
	}
	switch (ld->state) {
	case LD_STOPPING:
		LD_SET_STATE(ld, LD_ABORTING);
		SignalSema(ld->sema);
		if (WaitSema(ld->done_sema) < -1) {
			return -1;
		}
		if (WaitSema(ld->sema) < -1) {
			return -1;
		}
		if (ld->state != LD_STOPPED && ld->state != LD_FAILED) {
			return -1;
		}
		/* fall through */
	case LD_READY:
	case LD_STOPPED:
	case LD_FAILED:
	case LD_LOADED:
		if (ld->state == LD_LOADED && strcmp(ld->kernel, kernel) == 0
		    && ((ld->initrd[0] == '\0' && initrd == NULL) || strcmp(ld->initrd, initrd) == 0)) {
			ret = 0;
			break;
		}
		LD_SET_STATE(ld, LD_FAILED);
		ret = -1;
		strcpy(ld->kernel, kernel);
		strcpy(ld->initrd, initrd != NULL ? initrd : "");
		TerminateThread(ld->thid);
		if (StartThread(ld->thid, ld) >= 0) {
			LD_SET_STATE(ld, LD_LOADING);
			ret = 0;
		}
		break;
	default:
		ret = -1;
		break;
	}
	SignalSema(ld->sema);
	return ret;
}

/* Asks the loader thread to stop. */
int ld_stop(struct loader *ld)
{
	if (WaitSema(ld->sema) < -1) {
		return -1;
	}
	if (ld->state == LD_LOADING) {
		LD_SET_STATE(ld, LD_STOPPING);
	}
	SignalSema(ld->sema);
	return 0;
}

/* Deletes the thread and the semaphores of a loader. */
int ld_cleanup(struct loader *ld)
{
	if (ld->done_sema >= 0) {
		DeleteSema(ld->done_sema);
	}
	if (ld->sema >= 0) {
		DeleteSema(ld->sema);
	}
	if (ld->thid >= 0) {
		DeleteThread(ld->thid);
	}
	ld->thid = ld->sema = ld->done_sema = -1;
	LD_SET_STATE(ld, LD_CLOSED);
	return 0;
}

/* At the bottom of kernel memory: what ld_stub needs to start the kernel,
   then ld_stub itself. */
struct boot_header {
	u_int entry;
	u_int bss_start;    /* cleared up to bss_end */
	u_int bss_end;
	u_int arg[3];       /* the kernel's arguments */
	u_int code[1];
};

/* Places the SBIOS and boot data at the top of memory, moves the kernel
   to its link address and hands control to the stub below it. */
int ld_boot(struct loader *ld, struct ps2_bootinfo *bi, struct reloc_info *sbios)
{
	u_int addr;
	char *sbios_addr;
	char *strings;
	struct ps2_bootinfo *kbi;
	struct boot_header *hdr = (struct boot_header *)KSEG0_BASE;
	int size;
	u_int sp;

	if (WaitSema(ld->sema) < -1) {
		return -1;
	}
	switch (ld->state) {
	case LD_LOADING:
		LD_SET_STATE(ld, LD_BOOTING);
		SignalSema(ld->sema);
		if (WaitSema(ld->done_sema) < -1) {
			return -1;
		}
		if (WaitSema(ld->sema) < -1) {
			return -1;
		}
		if (ld->state != LD_LOADED) {
			goto out;
		}
		/* fall through */
	case LD_LOADED:
		break;
	default:
		return -1; /* NOTE: bug: leaves the state semaphore locked */
	}
	if (ld->prepare != NULL && ld->prepare(ld->arg, ld->msg, sizeof(ld->msg)) != 0) {
		LD_SET_STATE(ld, LD_FAILED);
		goto out;
	}
	addr = bi->maxmem;
	addr -= sbios->size;
	addr &= ~(EE_CACHE_LINE_SIZE - 1);
	sbios_addr = (char *)KSEG0(addr);
	addr -= bi->stringsize + 50;
	addr &= ~(sizeof(u_int) - 1);
	strings = (char *)KSEG0(addr);
	addr -= sizeof(struct ps2_bootinfo);
	addr &= ~(EE_QUADWORD_SIZE - 1);
	bi->maxmem = addr;
	kbi = (struct ps2_bootinfo *)KSEG0(addr);
	size = ld->hi - ld->lo;
	if ((int)addr < (int)_stack + (int)_stack_size) {
		dbg_printf("##### no space for SBIOS! #####\n");
		LD_SET_STATE(ld, LD_FAILED);
		goto out;
	}
	__asm__ volatile("move %0, $sp" : "=r"(sp));
	DPRINTF(("ld_boot: sp %08x, boot info at %08x\n", sp, addr));
	DPRINTF(
	    ("ld_boot: kernel %08x-%08x, entry %08x, SBIOS at %08x\n", ld->lo, ld->hi, ld->entry, (u_int)sbios_addr));

	dbg_clrflags(~DBG_SIO);
	cpu_set_status(cpu_get_status() & ~SR_KERNEL_DI);
	memset(hdr, 0, ld->lo - (u_int)hdr);
	((struct sbios_header *)sbios->entry)->subaddr = bi->reserved0;
	((struct sbios_header *)sbios->entry)->machtype = bi->mach_type;
	if (reloc_relocate(sbios, (u_int)sbios_addr) != 0) {
		DPRINTF(("ld_boot: cannot relocate the SBIOS\n"));
	}
	memcpy(sbios_addr, sbios->image, sbios->size);
	memmove((void *)ld->lo, (void *)(ld->lo + ld->base), size);
	sif_stop();

	memcpy(kbi, bi, sizeof(struct ps2_bootinfo));
	kbi->sbios_base = (u_int)sbios_addr;
	memcpy(strings, bi->stringdata, bi->stringsize);
	kbi->stringdata = strings;
	kbi->opt_string += strings - bi->stringdata;
	kbi->ver_vm += strings - bi->stringdata;
	kbi->ver_rb += strings - bi->stringdata;
	kbi->ver_model += strings - bi->stringdata;
	kbi->ver_ps1drv_rom += strings - bi->stringdata;
	kbi->ver_ps1drv_hdd += strings - bi->stringdata;
	kbi->ver_ps1drv_path += strings - bi->stringdata;
	kbi->ver_dvd_id += strings - bi->stringdata;
	kbi->ver_dvd_rom += strings - bi->stringdata;
	kbi->ver_dvd_hdd += strings - bi->stringdata;
	kbi->ver_dvd_path += strings - bi->stringdata;

	memcpy(hdr->code, ld_stub, ld_stub_end - ld_stub);
	hdr->entry = ld->entry;
	hdr->bss_start = (ld->hi + (EE_QUADWORD_SIZE - 1UL)) / EE_QUADWORD_SIZE * EE_QUADWORD_SIZE;
	hdr->bss_end = KSEG0(kbi->maxmem);
	hdr->arg[0] = 0;
	hdr->arg[1] = 0;
	hdr->arg[2] = (u_int)kbi;
	dcache_flush();
	icache_flush();
	((void (*)(struct boot_header *))hdr->code)(hdr);

out:
	SignalSema(ld->sema);
	return -1;
}

/* Tells the loader thread whether it was asked to stop; a semaphore error
   counts as a request. */
int ld_stopping(struct loader *ld)
{
	int ret;

	if (WaitSema(ld->sema) < 0) {
		return 1;
	}
	ret = ld->state == LD_STOPPING || ld->state == LD_ABORTING;
	SignalSema(ld->sema);
	return ret;
}

/* Reports at most 99 percent until the loader reaches LD_LOADED. */
int ld_progress(struct loader *ld)
{
	int ret;

	if (WaitSema(ld->sema) < 0) {
		return 0;
	}
	switch (ld->state) {
	case LD_LOADING:
	case LD_STOPPING:
	case LD_ABORTING:
	case LD_BOOTING:
		ret = 0;
		if (ld->total != 0) {
			ret = ld->loaded * LD_PROGRESS_DONE / ld->total;
			if (ret >= LD_PROGRESS_DONE) {
				ret = LD_PROGRESS_DONE - 1;
			}
		}
		break;
	case LD_READY:
	case LD_STOPPED:
		ret = LD_PROGRESS_IDLE;
		break;
	case LD_LOADED:
		ret = LD_PROGRESS_DONE;
		break;
	case LD_INVALID:
	case LD_FAILED:
	case LD_CLOSED:
	default:
		ret = LD_PROGRESS_ERROR;
		break;
	}
	SignalSema(ld->sema);
	return ret;
}

/* Returns 1 if a failed load was acknowledged. */
int ld_clear_error(struct loader *ld)
{
	int ret;

	if (WaitSema(ld->sema) < 0) {
		return 0;
	}
	if (ld->state == LD_FAILED) {
		ld->state = LD_STOPPED;
		ret = 1;
	} else {
		ret = 0;
	}
	SignalSema(ld->sema);
	return ret;
}

/* The loader thread: reads the kernel into a memory file at the end of
   the buffer and inflates it from there, then reads the initrd. */
void ld_thread(void *arg)
{
	struct loader *ld = arg;
	struct mem_entry ent;
	struct mem_dir dir;
	char path[32];
	int failed;
	void *fp;           /* the file being read: through fio, then zlib */
	int size, n, total;
	int unit;
	int reserve;
	int done;

	DPRINTF(("ld_thread\n"));
	ld->loaded = 0;
	failed = -1;
	fp = NULL;
	if (ld_stopping(ld)) {
		goto out;
	}
	fp = fio_fopen(ld->kernel, "r");
	if (fp == NULL) {
		LD_ERROR(ld, TXT_KERNEL_OPEN, ld->kernel);
		goto out;
	}
	size = fio_size(fp);
	if (size < 0) {
		LD_ERROR(ld, TXT_KERNEL_SIZE, ld->kernel);
		goto out;
	}
	total = size;
	if (ld->initrd[0] != '\0') {
		fio_close(fp);
		fp = fio_fopen(ld->initrd, "r");
		if (fp == NULL) {
			LD_ERROR(ld, TXT_INITRD_OPEN, ld->initrd);
			goto out;
		}
		n = fio_size(fp);
		if (n < 0) {
			LD_ERROR(ld, TXT_INITRD_SIZE, ld->initrd);
			goto out;
		}
		fio_close(fp);
		total = size + n;
		fp = fio_fopen(ld->kernel, "r");
		if (fp == NULL) {
			LD_ERROR(ld, TXT_KERNEL_OPEN, ld->kernel);
			goto out;
		}
	}
	LD_SET(ld, total, total);

	/* the compressed kernel goes at the end of the buffer */
	ent.name = "vmlinux";
	ent.data = (char *)((int)(ld->heap_end - size) & ~(EE_CACHE_LINE_SIZE - 1));
	ent.size = size;
	dir.entries = &ent;
	dir.count = 1;
	reserve = ld->heap_end - ent.data;
	if (ld->heap_end - ld->heap < reserve) {
		LD_ERROR(ld, TXT_KERNEL_LARGE, ld->kernel);
		goto out;
	}
	unit = mem_mount(&dir);
	if (unit < 0) {
		LD_ERROR(ld, TXT_KERNEL_READ, ld->kernel);
		goto out;
	}
	sprintf(path, "mem%d:%s", unit, ent.name);
	if (ld_stopping(ld)) {
		goto out; /* NOTE: bug: stopping here or a short read leaves the local directory mounted */
	}
	if (ld_read(ld, fp, ent.data, size) != size) {
		LD_ERROR(ld, TXT_KERNEL_READ, ld->kernel);
		goto out;
	}
	fio_close(fp);

	fp = gzopen(path, "r");
	ld->heap_end -= reserve;
	ld->entry = ld_load_elf(ld, fp);
	ld->heap_end += reserve;
	gzclose(fp);
	fp = NULL;
	mem_umount(unit, &dir);
	if (ld->entry == 0) {
		goto out;
	}
	if (ld_stopping(ld)) {
		goto out;
	}

	if (ld->initrd[0] != '\0') {
		fp = fio_fopen(ld->initrd, "r");
		if (fp == NULL) {
			LD_ERROR(ld, TXT_INITRD_OPEN, ld->initrd);
			goto out;
		}
		if (ld_stopping(ld) || ld_load_initrd(ld, fp) != 0) {
			fio_close(fp);
			fp = NULL;
			goto out;
		}
		fio_close(fp);
		fp = NULL;
	}
	failed = 0;

out:
	if (fp != NULL) {
		fio_close(fp);
	}
	WaitSema(ld->sema);
	if (ld->state == LD_ABORTING || ld->state == LD_BOOTING) {
		done = 1;
	} else {
		done = 0;
	}
	if (ld->state == LD_STOPPING || ld->state == LD_ABORTING) {
		LD_SET_STATE(ld, LD_STOPPED);
	} else {
		LD_SET_STATE(ld, failed == 0 ? LD_LOADED : LD_FAILED);
	}
	if (done) {
		SignalSema(ld->done_sema);
	}
	SignalSema(ld->sema);
	ExitThread();
}

/* the most read at a time, between the checks for a request to stop */
#define LD_GZ_CHUNK     0x800
#define LD_READ_CHUNK   0x20000

static int ld_gzread(struct loader *ld, gzFile gz, char *buf, int len)
{
	int total = 0;
	int n;

	while (len > 0) {
		if (ld_stopping(ld)) {
			return total;
		}
		n = gzread(gz, buf, len > LD_GZ_CHUNK ? LD_GZ_CHUNK : len);
		if (n <= 0) {
			return total != 0 ? total : -1;
		}
		total += n;
		len -= n;
		buf += n;
		ld->loaded += n;
	}
	return total;
}

static int ld_read(struct loader *ld, FIO *fp, char *buf, int len)
{
	int total = 0;
	int n;

	while (len > 0) {
		if (ld_stopping(ld)) {
			return total;
		}
		n = fio_read(fp, buf, len > LD_READ_CHUNK ? LD_READ_CHUNK : len);
		if (n <= 0) {
			return total != 0 ? total : -1;
		}
		total += n;
		len -= n;
		buf += n;
		ld->loaded += n;
	}
	return total;
}

/* Reserves space for SHT_NOBITS sections without reading them from the file. */
static int ld_load_section(struct loader *ld, gzFile gz, Elf32_Shdr *sh)
{
	if (sh->sh_type == SHT_NOBITS || !(sh->sh_flags & SHF_ALLOC)) {
		if (sh->sh_flags & SHF_ALLOC) {
			if (ld->hi < sh->sh_addr + sh->sh_size) {
				ld->hi = sh->sh_addr + sh->sh_size;
				ld->heap = LD_ADDR(ld, ld->hi);
			}
			if (ld->heap_end < ld->heap) {
				LD_ERROR(ld, TXT_KERNEL_LARGE, ld->kernel);
				return -1;
			}
		}
		return 0;
	}
	if (ld->lo == 0) {
		ld->lo = sh->sh_addr;
	}
	if (ld->hi < sh->sh_addr + sh->sh_size) {
		ld->hi = sh->sh_addr + sh->sh_size;
		ld->heap = LD_ADDR(ld, ld->hi);
	}
	if (LD_ADDR(ld, sh->sh_addr) + sh->sh_size > ld->heap_end) {
		LD_ERROR(ld, TXT_KERNEL_LARGE, ld->kernel);
		return -1;
	}
	if (gzseek(gz, sh->sh_offset, SEEK_SET) != sh->sh_offset
	    || ld_gzread(ld, gz, LD_ADDR(ld, sh->sh_addr), sh->sh_size) != sh->sh_size) {
		return -1;
	}
	return 0;
}

#ifdef LD_DEBUG
/* Checks the CRC stored in the last four bytes of the image, big-endian. */
int ld_crc_check(struct loader *ld, gzFile gz)
{
	struct crc c;
	u_int crc, sum;
	int len, n;

	len = 0;
	while ((n = ld_gzread(ld, gz, ld_buf, sizeof(ld_buf))) > 0) {
		len += n;
	}
	len -= sizeof(crc);
	DPRINTF(("ld_crc_check: %d bytes\n", len));
	gzseek(gz, len, SEEK_SET);
	ld_gzread(ld, gz, (char *)&crc, sizeof(crc));
	crc = (crc << 24) | ((crc & 0xff00) << 8) | ((crc >> 8) & 0xff00) | (crc >> 24);
	DPRINTF(("ld_crc_check: crc %08x\n", crc));
	gzseek(gz, 0, SEEK_SET);
	crc_init(&c);
	while (len > 0) {
		n = ld_gzread(ld, gz, ld_buf, len > sizeof(ld_buf) ? sizeof(ld_buf) : len);
		crc_update(&c, ld_buf, n);
		len -= n;
	}
	gzseek(gz, 0, SEEK_SET);
	sum = crc_final(&c);
	DPRINTF(("ld_crc_check: crc %08x, image %08x\n", crc, sum));
	return sum == crc;
}
#endif

/* Reads the kernel ELF image from gz into the buffer, by sections.
   Returns its entry point, or 0. */
unsigned int ld_load_elf(struct loader *ld, gzFile gz)
{
	int i;

#ifdef LD_DEBUG
	/* Only Sony's kernel ends with its CRC: a debug build shows whether it matches. */
	DPRINTF(("ld_load_elf: CRC %s\n", ld_crc_check(ld, gz) ? "ok" : "differs"));
#endif
	if (ld_gzread(ld, gz, (char *)&ld_ehdr, sizeof(ld_ehdr)) != sizeof(ld_ehdr)) {
		LD_ERROR(ld, TXT_ELF_HEADER, ld->kernel);
		return 0;
	}
	if (memcmp(ld_ehdr.e_ident, elf_magic, sizeof(elf_magic)) != 0) {
		LD_ERROR(ld, TXT_NOT_ELF, ld->kernel);
		return 0;
	}
	if (ld_stopping(ld)) {
		return 0;
	}
	if (gzseek(gz, ld_ehdr.e_phoff, SEEK_SET) != ld_ehdr.e_phoff
	    || ld_gzread(ld, gz, (char *)ld_phdr, ld_ehdr.e_phentsize * ld_ehdr.e_phnum)
	        != ld_ehdr.e_phentsize * ld_ehdr.e_phnum) {
		goto read_error;
	}
	if (ld_stopping(ld)) {
		return 0;
	}
	if (gzseek(gz, ld_ehdr.e_shoff, SEEK_SET) != ld_ehdr.e_shoff
	    || ld_gzread(ld, gz, (char *)ld_shdr, ld_ehdr.e_shentsize * ld_ehdr.e_shnum)
	        != ld_ehdr.e_shentsize * ld_ehdr.e_shnum) {
		goto read_error;
	}
	if (ld_stopping(ld)) {
		return 0;
	}
	for (i = 0; i < ld_ehdr.e_shnum; i++) {
		if (ld_load_section(ld, gz, &ld_shdr[i]) != 0) {
			goto read_error;
		}
		if (ld_stopping(ld)) {
			return 0;
		}
	}
	return ld_ehdr.e_entry;

read_error:
	LD_ERROR(ld, TXT_KERNEL_READ, ld->kernel);
	return 0;
}

/* Page-aligns the initrd with room for its header immediately before it. */
int ld_load_initrd(struct loader *ld, FIO *fp)
{
	unsigned int addr;
	struct initrd_header *hdr;
	int size;

	addr = ((ld->hi + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1)) - sizeof(struct initrd_header);
	if (addr < ld->hi) {
		addr += PAGE_SIZE;
	}
	size = fio_lseek(fp, 0, SEEK_END);
	fio_lseek(fp, 0, SEEK_SET);
	ld->hi = addr + size + sizeof(struct initrd_header);
	ld->heap = LD_ADDR(ld, ld->hi);
	if (ld->heap > ld->heap_end) {
		LD_ERROR(ld, TXT_INITRD_READ, ld->initrd);
		return -1;
	}
	/* from here on, the offset of the header in the buffer */
	addr &= ~KSEG0_BASE;
	hdr = (struct initrd_header *)(addr + ld->base);
	hdr->magic = INITRD_MAGIC;
	hdr->size = size;
	if (ld_read(ld, fp, (char *)(addr + ld->base + sizeof(struct initrd_header)), size) != size) {
		LD_ERROR(ld, TXT_INITRD_READ, ld->initrd);
		return -1;
	}
	return 0;
}
