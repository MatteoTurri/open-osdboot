/* loadelf 3.30: reads an EE executable, either all loadable segments or
 * one section by name. Two buffers alternate between file reads and DMA.
 */

#include <kernel.h>
#include <sysmem.h>
#include <modload.h>
#include <execfmt.h>
#include <ioman.h>
#include <sif.h>
#include <kerror.h>
#include <stdio.h>
#include <sysclib.h>
#include "loadfile.h"

#define ELF_HEAP_SIZE       0x10000
#define ELF_READ_SIZE       0x20000 /* split between the two buffers */
#define ELF_READ_TRIES      8       /* halve the allocation on each failure */
#define ELF_MAX_SEGMENTS    32
#define NEXT_BUFFER(i)      (((i) + 1) & 1)

#define EE_MIN_ADDR 0x80000      /* below it, the EE kernel */

static char version[] = "loadelf version 3.30\n";

typedef struct {
	char *data;
	u_int offset;
	u_int size;
	u_int dma;
} Buffer;

typedef struct {
	u_int size;
	u_int offset;
	Buffer buf[2];
	int current;
	int reserved; /* unused, but part of the layout */
} Stream;

typedef struct {
	int fd;
	const char *path;
	char *names;
	void *reserved; /* unused, but part of the layout */
	Elf32_Ehdr eh;
	Elf32_Phdr *ph;
	Elf32_Shdr *sh;
	void *extra; /* unused, but part of the layout */
} File;

typedef struct {
	int index;                  /* in the program header table */
	u_int offset;               /* in the file */
} Segment;

typedef int (*ReadBuffer)(int, Stream *, void *);

static int check_magic(Buffer *buf)
{
	u_char *p = (u_char *)buf->data;

	if (p[0] != 0x7f) {
		goto bad;
	}
	if (p[1] != 'E') {
		goto bad;
	}
	if (p[2] != 'L') {
		goto bad;
	}
	if (p[3] != 'F') {
		goto bad;
	}
	return 0;
bad:
	return -1;
}

static int check_header(File *f)
{
	if (f->eh.e_ident[EI_CLASS] != ELFCLASS32) {
		return -1;
	}
	if (f->eh.e_ident[EI_DATA] != ELFDATA2LSB) {
		return -2;
	}
	if (f->eh.e_type != ET_EXEC) {
		return -3;
	}
	if (f->eh.e_machine != EM_MIPS) {
		return -4;
	}
	if (f->eh.e_ehsize != sizeof(Elf32_Ehdr)) {
		return -5;
	}
	if (f->eh.e_phentsize != sizeof(Elf32_Phdr)) {
		return -6;
	}
	if (f->eh.e_shnum && f->eh.e_shentsize != sizeof(Elf32_Shdr)) {
		return -7;
	}
	return 1;
}

static int read_header(Stream *s, File *f)
{
	Buffer *buf = &s->buf[s->current];
	int ret;

	ret = check_magic(buf);
	if (ret < 0) {
		printf("File is not ELF format(%d)\n", ret);
		return KE_ILLEGAL_OBJECT;
	}
	memcpy(&f->eh, buf->data, sizeof(f->eh));
	ret = check_header(f);
	if (ret < 0) {
		printf("File is not for target architecture(%d)\n", ret);
		return KE_ILLEGAL_OBJECT;
	}
	return 0;
}

static int read_program_headers(Stream *s, File *f)
{
	int size = f->eh.e_phentsize * f->eh.e_phnum;

	f->ph = HeapAlloc(size);
	if (!f->ph) {
		return KE_NO_MEMORY;
	}
	memcpy(f->ph, s->buf[s->current].data + f->eh.e_phoff, size); /* NOTE: bug: assumes all headers fit */
	return 0;
}

static int read_section_headers(File *f)
{
	int size;

	lseek(f->fd, f->eh.e_shoff, SEEK_SET);
	size = f->eh.e_shentsize * f->eh.e_shnum;
	f->sh = HeapAlloc(size);
	if (!f->sh) {
		return KE_NO_MEMORY;
	}
	if (read(f->fd, f->sh, size) != size) {
		HeapFree(f->sh);
		f->sh = NULL;
		return KE_FILEERR;
	}
	return 0;
}

static int read_names(File *f)
{
	Elf32_Shdr *sh = &f->sh[f->eh.e_shstrndx]; /* NOTE: bug: unchecked string table index */

	if (sh->sh_type != SHT_STRTAB || sh->sh_flags || sh->sh_link || sh->sh_info) {
		f->names = NULL;
		return KE_ILLEGAL_OBJECT;
	}
	f->names = HeapAlloc(sh->sh_size);
	if (!f->names) {
		return KE_NO_MEMORY;
	}
	lseek(f->fd, sh->sh_offset, SEEK_SET);
	if (read(f->fd, f->names, sh->sh_size) != sh->sh_size) {
		HeapFree(f->names);
		f->names = NULL;
		return KE_FILEERR;
	}
	return 0;
}

/* Puts the segments in file order for a single forward pass. */
static void sort_segments(int count, Segment *list)
{
	int i, j;
	Segment item;

	for (i = 1; i < count; i++) {
		item = list[i];
		for (j = i - 1; j >= 0 && list[j].offset > item.offset; j--) {
			list[j + 1] = list[j];
		}
		list[j + 1] = item;
	}
}

static int read_buffer(int fd, Stream *s, void *arg)
{
	Buffer *buf = &s->buf[s->current];

	buf->offset = s->offset;
	buf->size = read(fd, buf->data, s->size); /* NOTE: bug: EOF stalls refills and errors become unsigned sizes */
	s->offset += buf->size;
	return 0;
}

#define SET_TRANSFER(dma, buf, offset, dest, count) \
    { \
        (dma).data = (u_int)((buf)->data + (offset)); \
        (dma).addr = (dest); \
        (dma).size = (count); \
        (dma).mode = 0; \
    }

static int load_segments(Stream *s, File *f, void *arg, ReadBuffer fill)
{
	sceSifDmaData dma;
	Segment list[ELF_MAX_SEGMENTS];           /* NOTE: bug: no limit on the number of nonempty PT_LOAD entries */
	int state;
	int i, count;

	if (!f->ph) {
		return KE_ILLEGAL_OBJECT;
	}
	count = 0;
	for (i = 0; i < f->eh.e_phnum; i++) {
		if (f->ph[i].p_type == PT_LOAD && f->ph[i].p_filesz) {
			list[count].index = i;
			list[count].offset = f->ph[i].p_offset;
			count++;
		}
	}
	sort_segments(count, list);
	printf("Input ELF format filename = %s\n", f->path);
	for (i = 0; i < count; i++) {
		Elf32_Phdr *ph = &f->ph[list[i].index];
		u_int left = ph->p_filesz;
		u_int done = 0;

		printf("%d %08x %08x ", list[i].index, ph->p_vaddr, left);
		while (left) {
			Buffer *buf;
			u_int offset, pos, size;

			printf(".");
			buf = &s->buf[s->current];
			while (sceSifDmaStat(buf->dma) >= 0) {
			}
			pos = ph->p_offset + done;
			while (pos >= s->offset) {
				if (fill(f->fd, s, arg)) {
					return KE_FILEERR;
				}
			}
			offset = pos - buf->offset;
			size = left;
			if (buf->size - offset < left) {
				size = buf->size - offset;
			}
			SET_TRANSFER(dma, buf, offset, ph->p_vaddr + done, size);
			CpuSuspendIntr(&state);
			buf->dma = sceSifSetDma(&dma, 1); /* NOTE: bug: advances even if DMA fails */
			CpuResumeIntr(state);
			done += size;
			left -= size;
			if (left) {
				s->current = NEXT_BUFFER(s->current);
			}
		}
		printf("\n");
	}
	printf("Loaded, %s\n", f->path);
	return 0;
}

static int load_section(Stream *s, File *f, int mode, const char *section)
{
	sceSifDmaData dma;
	int state;
	Elf32_Shdr *sh = NULL;
	int i, ret;
	u_int left, done;

	if (read(f->fd, &f->eh, sizeof(f->eh)) != sizeof(f->eh)) {
		return KE_FILEERR;
	}
	ret = read_section_headers(f);
	if (ret < 0) {
		return ret;
	}
	ret = read_names(f);
	if (ret < 0) {
		return ret;
	}
	for (i = 0; i < f->eh.e_shnum; i++) {
		sh = &f->sh[i];
		if (!strcmp(f->names + sh->sh_name, section) && sh->sh_size) { /* NOTE: bug: unchecked name offset */
			break;
		}
		sh = NULL;
	}
	if (!sh) {
		return KE_ILLEGAL_OBJECT;
	}
	if (sh->sh_addr < EE_MIN_ADDR) {
		return KE_ILLEGAL_OBJECT;
	}
	lseek(f->fd, sh->sh_offset, SEEK_SET);
	s->offset = sh->sh_offset;
	left = sh->sh_size;
	done = 0;
	printf("%s: %08x %08x ", section, sh->sh_addr, left);
	while (left) {
		Buffer *buf;
		u_int offset, pos, size;

		printf(".");
		buf = &s->buf[s->current];
		while (sceSifDmaStat(buf->dma) >= 0) {
		}
		pos = sh->sh_offset + done;
		while (pos >= s->offset) {
			read_buffer(f->fd, s, NULL);
		}
		offset = pos - buf->offset;
		size = left;
		if (buf->size - offset < left) {
			size = buf->size - offset;
		}
		SET_TRANSFER(dma, buf, offset, sh->sh_addr + done, size);
		CpuSuspendIntr(&state);
		buf->dma = sceSifSetDma(&dma, 1); /* NOTE: bug: advances even if DMA fails */
		CpuResumeIntr(state);
		done += size;
		left -= size;
		if (left) {
			s->current = NEXT_BUFFER(s->current);
		}
	}
	printf("\nLoaded, %s:%s\n", f->path, section);
	return 0;
}

static int load_all(Stream *s, File *f, int *entry, int *gp)
{
	int i, ret;

	read_buffer(f->fd, s, NULL);
	ret = read_header(s, f);
	if (ret < 0) {
		return ret;
	}
	ret = read_program_headers(s, f);
	if (ret < 0) {
		return ret;
	}
	for (i = 0; i < f->eh.e_phnum; i++) {
		Elf32_Phdr *ph = &f->ph[i];

		if (ph->p_type == PT_LOAD && ph->p_filesz && ph->p_vaddr < EE_MIN_ADDR) {
			return KE_ILLEGAL_OBJECT;
		}
	}
	ret = load_segments(s, f, NULL, read_buffer);
	if (ret < 0) {
		return ret;
	}
	*entry = f->eh.e_entry;
	*gp = 0;
	printf("start address %#08x\n", *entry);
	printf("gp address %#08x\n", *gp);
	return 0;
}

static void init_file(File *f)
{
	f->fd = -1;
	f->path = NULL;
	f->names = NULL;
	f->reserved = NULL;
	f->ph = NULL;
	f->sh = NULL;
	f->extra = NULL;
}

typedef struct {
	int (*segments)(Stream *, File *, void *, ReadBuffer);
	int (*header)(Stream *, File *);
	int (*program_headers)(Stream *, File *);
	void *(*alloc)(int);
	void (*release)(void *);
	int (*card)(Stream *, File *, int, int, int *, int *);
	int (*disk)(Stream *, File *, int *, int *);
	void *reserved; /* unused, but part of the layout */
} Callbacks;

static int load_file(const char *path, int mode, const char *section, int *entry, int *gp, int encrypted)
{
	Stream stream;
	File file;
	Callbacks cb;
	CheckKelfPath_t check;
	SetLoadfileCallbacks_t setup;
	int port, slot;
	int size, ret;
	int i;
	void *heap;
	char *data;

	printf("%s", version);
	init_file(&file);
	file.path = path;
	file.fd = open(path, O_RDONLY);
	if (file.fd < 0) {
		printf("Cannot openfile\n");
		return KE_NOFILE;
	}
	heap = InitHeap(0, ELF_HEAP_SIZE);
	if (!heap) {
		printf("Error Can't Get heap buffer\n");
		close(file.fd);
		return KE_NO_MEMORY;
	}
	size = ELF_READ_SIZE;
	for (i = 0; i < ELF_READ_TRIES; i++) {
		CpuDisableIntr();
		data = AllocSysMemory(ALLOC_LAST, size, NULL);
		CpuEnableIntr();
		if (data) {
			break;
		}
		size /= 2;
	}
	if (!data) {
		printf("Error Can't Get read buffer\n");
		FreeSysMemory(heap);
		close(file.fd);
		return KE_NO_MEMORY;
	}
	stream.current = 0;
	stream.size = size / (sizeof(stream.buf) / sizeof(stream.buf[0]));
	stream.offset = 0;
	for (i = 0; i < sizeof(stream.buf) / sizeof(stream.buf[0]); i++) {
		stream.buf[i].data = data + stream.size * i;
		stream.buf[i].offset = 0;
		stream.buf[i].size = 0;
		stream.buf[i].dma = 0;
	}
	ret = KE_ILLEGAL_OBJECT;
	if (encrypted) {
		GetLoadfileCallbacks(&check, &setup);
		if (setup) {
			cb.segments = load_segments;
			cb.header = read_header;
			cb.program_headers = read_program_headers;
			cb.alloc = HeapAlloc;
			cb.release = HeapFree;
			setup(&cb);
			if (check && check(path, &port, &slot)) {
				if (cb.card) {
					ret = cb.card(&stream, &file, port, slot, entry, gp);
				}
			} else {
				if (cb.disk) {
					ret = cb.disk(&stream, &file, entry, gp);
				}
			}
		}
	} else if (!strcmp(section, "all")) {
		ret = load_all(&stream, &file, entry, gp);
	} else {
		ret = load_section(&stream, &file, mode, section); /* NOTE: bug: leaves entry and gp unset */
	}
	FreeSysMemory(data); /* NOTE: bug: the last DMA may still be reading the buffer */
	FreeSysMemory(heap);
	close(file.fd);
	return ret;
}

int LoadElf(const char *file, int mode, const char *section, int *entry, int *gp)
{
	if (IsIllegalBootDevice(file)) {
		return KE_ILLEGAL_OBJECT;
	}
	return load_file(file, mode, section, entry, gp, 0);
}

int LoadKelf(const char *file, int mode, const char *section, int *entry, int *gp)
{
	if (strcmp(section, "all")) {
		return KE_ILLEGAL_MODE;
	}
	return load_file(file, mode, section, entry, gp, 1);
}
