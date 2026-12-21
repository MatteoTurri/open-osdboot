"""Reading little-endian ELF32 files: the MIPS objects of the build, the programs
it links and the IOP modules (IRX)."""
import collections
import struct

EHDR_SIZE, PHDR_SIZE, SHDR_SIZE = 0x34, 0x20, 0x28
SHT_PROGBITS, SHT_SYMTAB, SHT_STRTAB, SHT_RELA, SHT_NOBITS, SHT_REL = 1, 2, 3, 4, 8, 9
SHF_WRITE, SHF_ALLOC, SHF_EXECINSTR, SHF_MIPS_GPREL = 1, 2, 4, 0x10000000
SHN_UNDEF, SHN_LORESERVE, SHN_MIPS_SCOMMON, SHN_COMMON = 0, 0xff00, 0xff03, 0xfff2
STB_LOCAL, STB_GLOBAL = 0, 1
STT_FUNC = 2
R_MIPS_32, R_MIPS_26, R_MIPS_HI16, R_MIPS_LO16, R_MIPS_GPREL16 = 2, 4, 5, 6, 7

SYM = struct.Struct('<3I2BH')           # name, value, size, info, other, section index
REL = struct.Struct('<2I')              # offset, info (symbol index << 8 | type)

# The .iopmod section of an IOP module: the address of its ModuleInfo "Module" (NO_MODULE_INFO
# in a module without one), the entry point, gp, the sizes of .text, of .rodata, .data and .sdata
# together, and of .sbss and .bss, the version; then the name, NUL-terminated.
IOPMOD = struct.Struct('<6IH')
NO_MODULE_INFO = 0xffffffff

Shdr = collections.namedtuple('Shdr', 'name type flags addr offset size link info addralign entsize')


def align(n, a):
    return (n + a - 1) & -a


class Elf:
    """The section headers of an ELF file (sh), their names, and what they hold."""

    def __init__(self, data):
        self.data = bytes(data)
        shoff, = struct.unpack_from('<I', data, 0x20)
        shnum, shstrndx = struct.unpack_from('<2H', data, 0x30)
        self.sh = [Shdr._make(struct.unpack_from('<10I', data, shoff + SHDR_SIZE * i))
                   for i in range(shnum)]
        self.names = [self.string(shstrndx, sh.name) for sh in self.sh]

    def string(self, table, off):
        """The string at off in the string table of section index table."""
        start = self.sh[table].offset + off
        return self.data[start:self.data.index(b'\0', start)].decode()

    def index(self, name):
        """The index of the section name, None if there is none."""
        return self.names.index(name) if name in self.names else None

    def contents(self, section):
        """The bytes of a section, given by name or index; zeros for one without
        contents (.bss)."""
        sh = self.sh[section if isinstance(section, int) else self.names.index(section)]
        if sh.type == SHT_NOBITS:
            return bytes(sh.size)
        return self.data[sh.offset:sh.offset + sh.size]

    def symbols(self):
        """(name, value, size, info, section index) of each symbol, in the order of the
        symbol table."""
        for sh in self.sh:
            if sh.type == SHT_SYMTAB:
                for off in range(sh.offset, sh.offset + sh.size, SYM.size):
                    name, value, size, info, _, shndx = SYM.unpack_from(self.data, off)
                    yield self.string(sh.link, name), value, size, info, shndx

    def relocs(self, i):
        """(offset, type, symbol index) of the relocations of section index i."""
        for sh in self.sh:
            if sh.type == SHT_REL and sh.info == i:
                for off in range(sh.offset, sh.offset + sh.size, REL.size):
                    offset, info = REL.unpack_from(self.data, off)
                    yield offset, info & 0xff, info >> 8
