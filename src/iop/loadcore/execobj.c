/*
 * LOADCORE: the executables it loads, MIPS COFF, ELF and the relocatable
 * ELF of the IRX modules: their headers, their loading and their relocation.
 */

#include <types.h>
#include <kerror.h>
#include <execfmt.h>
#include "lcpriv.h"

static void loadcoff(void *image);
static void loadelf(void *image);
static void loadrelelf(void *image, FileInfo_t *fi);
static void CopySection(void *src, void *dst, u_int size);
static void ZeroSection(u_int *p, int nwords);

/* Fills fi from the headers of an executable; returns its EXEC_* type, or KE_ERROR. */
int ProbeExecutableObject(void *image, FileInfo_t *fi)
{
	struct filehdr *fh = image;
	struct aouthdr *ah = (struct aouthdr *)(fh + 1);
	struct scnhdr *sh = (struct scnhdr *)(ah + 1);
	Elf32_Ehdr *eh;
	Elf32_Phdr *ph;
	struct iopmod *im;

	/* a MIPS COFF executable: a plausible number of sections, and the first one at the text */
	if (fh->f_magic == MIPSELMAGIC && ah->magic == OMAGIC && fh->f_nscns < COFF_SECTION_LIMIT
	    && fh->f_opthdr == sizeof(struct aouthdr) && (fh->f_flags & F_EXEC) && sh->s_paddr == ah->text_start) {
		if (ah->vstamp == VSTAMP_RELOC)
			return KE_ERROR;
		fi->type = EXEC_COFF;
		fi->entry = ah->entry;
		fi->gp = ah->gp_value;
		fi->text_start = ah->text_start;
		fi->text_size = ah->tsize;
		fi->data_size = ah->dsize;
		fi->bss_size = ah->bsize;
		fi->memsize = ah->bss_start + ah->bsize - ah->text_start;
		fi->modinfo = ah->modinfo;
		return fi->type;
	}
	eh = image;
	ph = (Elf32_Phdr *)((char *)image + eh->e_phoff);
	/* an ELF of the IOP: two segments, the iopmod and the module */
	if (eh->e_ident[EI_CLASS] == ELFCLASS32 && eh->e_ident[EI_DATA] == ELFDATA2LSB && eh->e_machine == EM_MIPS
	    && eh->e_phentsize == sizeof(Elf32_Phdr) && eh->e_phnum == 2 && ph->p_type == PT_SCE_IOPMOD
	    && (eh->e_type == ET_SCE_IOPRELEXEC || eh->e_type == ET_EXEC)) {
		if (eh->e_type == ET_SCE_IOPRELEXEC)
			fi->type = EXEC_IRX;
		else
			fi->type = EXEC_ELF;
		im = (struct iopmod *)((char *)image + ph->p_offset);
		fi->entry = im->entry;
		fi->gp = im->gp;
		fi->text_start = ph[1].p_vaddr;
		fi->text_size = im->text_size;
		fi->data_size = im->data_size;
		fi->bss_size = im->bss_size;
		fi->memsize = ph[1].p_memsz;
		fi->modinfo = im->modinfo;
		return fi->type;
	}
	fi->type = KE_ERROR;
	return KE_ERROR;
}

/* Loads an executable probed into fi at fi->text_start, and fills the record before its text. */
int LoadExecutableObject(void *image, FileInfo_t *fi)
{
	switch (fi->type) {
	case EXEC_COFF:
		loadcoff(image);
		break;
	case EXEC_ELF:
		loadelf(image);
		break;
	case EXEC_IRX:
		loadrelelf(image, fi);
		break;
	default:
		return KE_ERROR;
	}
	CopyModInfo(fi, (ModuleInfo_t *)(fi->text_start - MODINFO_SIZE));
	return KE_OK;
}

void CopyModInfo(FileInfo_t *fi, ModuleInfo_t *mi)
{
	mi->next = NULL;
	mi->name = NULL;
	mi->version = 0;
	mi->flags = 0;
	mi->id = 0;
	if ((u_int)fi->modinfo + 1 != 0) {     /* -1: no module information */
		mi->name = fi->modinfo->name;
		mi->version = fi->modinfo->version;
	}
	mi->entry = fi->entry;
	mi->gp = fi->gp;
	mi->text_start = fi->text_start;
	mi->text_size = fi->text_size;
	mi->data_size = fi->data_size;
	mi->bss_size = fi->bss_size;
}

static void loadcoff(void *image)
{
	struct aouthdr *ah = (struct aouthdr *)((struct filehdr *)image + 1);
	struct scnhdr *sh = (struct scnhdr *)(ah + 1);
	char *p = (char *)image + sh->s_scnptr;

	CopySection(p, (void *)ah->text_start, ah->tsize);
	CopySection(p + ah->tsize, (void *)ah->data_start, ah->dsize);
	if (ah->bss_start && ah->bsize)
		ZeroSection((u_int *)ah->bss_start, ah->bsize >> 2);
}

static void loadelf(void *image)
{
	Elf32_Ehdr *eh = image;
	Elf32_Phdr *ph = (Elf32_Phdr *)((char *)image + eh->e_phoff);

	CopySection((char *)image + ph[1].p_offset, (void *)ph[1].p_vaddr, ph[1].p_filesz);
	if (ph[1].p_memsz > ph[1].p_filesz)
		ZeroSection((u_int *)(ph[1].p_vaddr + ph[1].p_filesz), (ph[1].p_memsz - ph[1].p_filesz) >> 2);
}

/* Loads a relocatable ELF at fi->text_start and relocates it there. */
static void loadrelelf(void *image, FileInfo_t *fi)
{
	Elf32_Ehdr *eh = image;
	Elf32_Phdr *ph;
	Elf32_Shdr *sh;
	u_int base = fi->text_start;
	int i;

	ph = (Elf32_Phdr *)((char *)image + eh->e_phoff);
	sh = (Elf32_Shdr *)((char *)image + eh->e_shoff);
	fi->entry += base;
	fi->gp += base;
	if ((u_int)fi->modinfo + 1 != 0)
		fi->modinfo = (ModuleInfo *)((u_int)fi->modinfo + base);
	CopySection((char *)image + ph[1].p_offset, (void *)fi->text_start, ph[1].p_filesz);
	if (ph[1].p_memsz > ph[1].p_filesz)
		ZeroSection((u_int *)(fi->text_start + ph[1].p_filesz), (ph[1].p_memsz - ph[1].p_filesz) >> 2);
	for (i = 1; i < eh->e_shnum; i++) {
		if (sh[i].sh_type == SHT_REL)
			ApplyElfRelSection((void *)base, (Elf32_Rel *)(sh[i].sh_offset + (u_int)image),
			    sh[i].sh_size / sh[i].sh_entsize, sh[sh[i].sh_info].sh_addr, sh[sh[i].sh_info].sh_size);
	}
}

/*
 * Applies nrels relocations to a module loaded at text, which was linked at 0.
 * An R_MIPS_HI16 takes the R_MIPS_LO16 after it with it, as the two halves of
 * one address. The section the relocations are for is not looked at.
 */
void ApplyElfRelSection(void *text, Elf32_Rel *rel, int nrels, u_int sect_addr, u_int sect_size)
{
	Elf32_Rel *r;
	u_int *p, *q;
	u_int v;
	int i;

	for (i = 0; i < nrels; i++, rel++) {
		r = rel;
		p = (u_int *)(r->r_offset + (u_int)text);
		switch (ELF32_R_TYPE(r->r_info)) {
		case R_MIPS_16:
			v = *(short *)p;
			v += (u_int)text;
			*p = MIPS_SET_IMM(*p, v);
			if (i < nrels)
				v = 0;      /* redundant as written */
			break;
		case R_MIPS_32:
			v = *p;
			v += (u_int)text;
			*p = v;
			break;
		case R_MIPS_26:
			v = *p;
			v = (v & MIPS_TARGET_MASK) << 2;
			v |= (u_int)p & 0xf0000000;     /* the 256 MB region of the jump */
			v += (u_int)text;
			*p = (*p & ~MIPS_TARGET_MASK) | (v << 4 >> 6);
			break;
		case R_MIPS_HI16:
			if (i < nrels + 1)
				v = 0;      /* redundant as written */
			q = (u_int *)(r[1].r_offset + (u_int)text); /* NOTE: bug: assumes a following LO16 */
			rel++;
			i++;
			v = *(short *)p;
			v = (v << 16) + *(short *)q;
			v += (u_int)text;
			/* the high half, rounded for the signed low half */
			*p = MIPS_SET_IMM(*p, MIPS_HI16(v));
			*q = MIPS_SET_IMM(*q, v);
			break;
		case R_MIPS_NONE:
		case R_MIPS_REL32:
		case R_MIPS_LO16:       /* applied with its R_MIPS_HI16 */
			break;
		}
	}
}

static void CopySection(void *src, void *dst, u_int size)
{
	u_int *s = src;
	u_int *d = dst;
	u_int *end = s + (size >> 2);

	while (s < end)
		*d++ = *s++;
}

static void ZeroSection(u_int *p, int nwords)
{
	while (nwords > 0) {
		*p++ = 0;
		nwords--;
	}
}
