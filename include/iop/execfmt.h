/* The executable formats of the IOP, MIPS COFF and ELF, as loadcore and modload read them. */

#ifndef IOP_EXECFMT_H
#define IOP_EXECFMT_H

#include <types.h>

/* COFF: the file header, the a.out header, then the section headers */
struct filehdr {
	u_short f_magic;
	u_short f_nscns;            /* the number of sections */
	int f_timdat;
	int f_symptr;
	int f_nsyms;
	u_short f_opthdr;           /* the size of the a.out header */
	u_short f_flags;
};

#define COFF_SECTION_LIMIT 32
#define MIPSELMAGIC     0x162
#define F_EXEC          0x0002  /* f_flags: no unresolved references */

struct aouthdr {
	short magic;
	short vstamp;
	int tsize;
	int dsize;
	int bsize;
	int entry;
	int text_start;
	int data_start;
	int bss_start;
	int gprmask;
	int cprmask[3];
	void *modinfo;              /* the ModuleInfo of an IOP module, or -1 */
	int gp_value;
};

#define OMAGIC          0x107
#define VSTAMP_RELOC    0x7001  /* a relocatable COFF module, which this loader does not take */

struct scnhdr {
	char s_name[8];
	int s_paddr;
	int s_vaddr;
	int s_size;
	int s_scnptr;               /* the offset of the contents in the file */
	int s_relptr;
	int s_lnnoptr;
	u_short s_nreloc;
	u_short s_nlnno;
	int s_flags;
};

/* ELF */
typedef struct {
	u_char e_ident[16];
	u_short e_type;
	u_short e_machine;
	u_int e_version;
	u_int e_entry;
	u_int e_phoff;
	u_int e_shoff;
	u_int e_flags;
	u_short e_ehsize;
	u_short e_phentsize;
	u_short e_phnum;
	u_short e_shentsize;
	u_short e_shnum;
	u_short e_shstrndx;
} Elf32_Ehdr;

#define EI_CLASS        4
#define EI_DATA         5
#define ELFCLASS32      1
#define ELFDATA2LSB     1
#define ET_EXEC         2
#define ET_SCE_IOPRELEXEC 0xff80
#define EM_MIPS         8

typedef struct {
	u_int p_type;
	u_int p_offset;
	u_int p_vaddr;
	u_int p_paddr;
	u_int p_filesz;
	u_int p_memsz;
	u_int p_flags;
	u_int p_align;
} Elf32_Phdr;

#define PT_LOAD         1
#define PT_SCE_IOPMOD   0x70000080      /* the first segment: the module's iopmod; the second is the module */

typedef struct {
	u_int sh_name;
	u_int sh_type;
	u_int sh_flags;
	u_int sh_addr;
	u_int sh_offset;
	u_int sh_size;
	u_int sh_link;
	u_int sh_info;              /* of SHT_REL: the section the relocations apply to */
	u_int sh_addralign;
	u_int sh_entsize;
} Elf32_Shdr;

#define SHT_STRTAB      3
#define SHT_RELA        4
#define SHT_REL         9

typedef struct {
	u_int r_offset;
	u_int r_info;
} Elf32_Rel;

#define ELF32_R_TYPE(info)      ((info) & 0xff)

/* Fields patched by MIPS relocations. */
#define MIPS_IMM_MASK       0xffff
#define MIPS_TARGET_MASK    0x3ffffff
#define MIPS_SET_IMM(insn, value) (((insn) & 0xffff0000) | ((value) & MIPS_IMM_MASK))
#define MIPS_HI16(value)    ((((value) >> 15) + 1) >> 1) /* signed low half */

#define R_MIPS_NONE     0
#define R_MIPS_16       1
#define R_MIPS_32       2
#define R_MIPS_REL32    3
#define R_MIPS_26       4
#define R_MIPS_HI16     5
#define R_MIPS_LO16     6

/* the contents of the iopmod segment */
struct iopmod {
	void *modinfo;              /* the ModuleInfo, or -1 */
	u_int entry;
	u_int gp;
	u_int text_size;
	u_int data_size;
	u_int bss_size;
	u_short version;
	char name[1];
};

/* Applies nrels relocations to the module whose text is at text (loadcore). */
void ApplyElfRelSection(void *text, Elf32_Rel *rel, int nrels, u_int sect_addr, u_int sect_size);

#endif /* IOP_EXECFMT_H */
