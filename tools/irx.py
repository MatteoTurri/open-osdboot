#!/usr/bin/env python3
"""Link relocatable objects into an IOP module (IRX): irx.py [--pad] [-G size] <out.irx> <obj>...

The module is loaded at any address, so it keeps its relocations: every one
is written again against address 0, without a symbol, in the order of the
objects. A gp-relative one (R_MIPS_GPREL16) is resolved here and not kept,
since gp moves with the module. The sections follow one another from 0:
.text, .rodata, .data, .sdata, .sbss, .bss, and gp points 0x7ff0 past the end
of .data. Each object's part of a section
starts and ends on a 16-byte boundary, as SCE's IOP assembler left them;
the part of an object from an assembler that does not pad is padded here.
The common symbols (variables defined without a value and not static) are
placed as SCE's linker placed those of STDIO and IOMAN: those of up to 8 bytes,
its -G size, in .sbss after .sdata, the others in .bss after the
objects' parts. Each section takes them in the order of the linker's symbol
table, GNU ld's hash table of 4051 chains, walked from the first chain, the
symbol entered last first within a chain.
The .iopmod section tells the loader where the ModuleInfo "Module" and the
entry point "start" are, the sizes, and the name and version Module holds.
A module that defines no Module, as BBSYS102 and the loader of the reset images, has -1 there,
version 0 and an empty name.
With --pad the file ends with zeros up to a multiple of 16 bytes, as EESYNC
does: its size is that of its place in a ROMDIR image.
With -G and a size the largest common symbol put in .sbss is that size
instead of 8, as the linker's -G option; with -G 0 every common symbol goes to .bss, as in LIBSD.
Next to the module, <out.irx>.map lists its functions, one a line: the address in the module, the
size, the name and the object, and nonmatching for a function kept as assembly (INCLUDE_ASM)
(tools/progress.py reads it).
"""
import argparse
import struct
import sys
import types

import elf
from elf import (EHDR_SIZE, PHDR_SIZE, SHDR_SIZE, SHT_PROGBITS, SHT_SYMTAB, SHT_STRTAB,
                 SHT_NOBITS, SHT_REL, SHF_WRITE, SHF_ALLOC, SHF_EXECINSTR, SHF_MIPS_GPREL,
                 SHN_UNDEF, SHN_LORESERVE, SHN_COMMON, STB_GLOBAL, STT_FUNC, R_MIPS_32,
                 R_MIPS_26, R_MIPS_HI16, R_MIPS_LO16, R_MIPS_GPREL16, align)

ET_SCE_IOPRELEXEC, EM_MIPS, EV_CURRENT, EF_MIPS_NOREORDER = 0xff80, 8, 1, 1
PT_LOAD, PT_IOPMOD = 1, 0x70000080
PF_R, PF_RWX = 4, 7
SHT_IOPMOD = 0x70000080
LOADED = ('.text', '.rodata', '.data', '.sdata', '.bss')
RELOCATED = LOADED[:-1]
GP_OFFSET = 0x7ff0      # gp points this far past the start of the small data,
                        # here the end of .data, so that 16-bit offsets reach 64 KB
GP_SIZE = 8             # the largest common symbol put in .sbss
BFD_HASH_SIZE = 4051    # the chains of the linker's symbol table


def bfd_hash(name):
    """The hash of a symbol name in the linker's symbol table (BFD's)."""
    h = 0
    for c in name.encode():
        h = (h + c + (c << 17)) & 0xffffffff
        h ^= h >> 2
    n = len(name.encode())
    h = (h + n + (n << 17)) & 0xffffffff
    return h ^ (h >> 2)


class Object(elf.Elf):
    """A relocatable object, with the address in the module of each of its loaded sections."""

    def __init__(self, path):
        super().__init__(open(path, 'rb').read())
        self.path = path
        self.base = {}                          # section index: address in the module
        # (name, value, binding, section index, size), and the type of each; a small common
        # symbol is common like any other
        self.syms, self.types = [], []
        for name, value, size, info, shndx in self.symbols():
            if shndx == elf.SHN_MIPS_SCOMMON:
                shndx = SHN_COMMON
            self.syms.append((name, value, info >> 4, shndx, size))
            self.types.append(info & 15)
        for name, sh in zip(self.names, self.sh):
            # code or data of another section would be lost (.rodata.str, ...);
            # the MIPS sections of their own types (.reginfo, ...) are not loaded
            if sh.type in (SHT_PROGBITS, SHT_NOBITS) and sh.flags & SHF_ALLOC and sh.size \
                    and name not in LOADED:
                sys.exit(f'error: {path}: section {name} cannot go into a module')


def commons(objs):
    """The common symbols no object defines, as (name, alignment, size), in the order
    of the linker's symbol table: GNU ld's hash table of 4051 chains, walked from the
    first chain, the symbol entered last first within a chain."""
    # for a common symbol st_value is its alignment. Two of one name take the larger
    # size and alignment, as a linker merges them
    defined = {name for ob in objs for name, _, bind, shndx, _ in ob.syms
               if bind == STB_GLOBAL and SHN_UNDEF < shndx < SHN_LORESERVE}
    found = {}
    for ob in objs:
        for name, alignment, bind, shndx, sz in ob.syms:
            if shndx == SHN_COMMON and name not in defined:
                old_align, old_size = found.get(name, (1, 0))
                found[name] = (max(old_align, alignment), max(old_size, sz))
    seen = list(dict.fromkeys(name for ob in objs for name, _, bind, _, _ in ob.syms if bind == STB_GLOBAL))
    order = sorted(found, key=lambda n: (bfd_hash(n) % BFD_HASH_SIZE, -seen.index(n)))
    return [(n, *found[n]) for n in order]


def link(objs, gp_size=GP_SIZE):
    """The module laid out: the image, start and size of each section, the address of each
    symbol (defs), the relocations to write and the alignment of .sbss."""
    order = commons(objs)
    small = [c for c in order if c[2] <= gp_size]
    large = [c for c in order if c[2] > gp_size]
    # layout: the sections one after another from 0, each object's part 16-aligned
    # and padded to 16 bytes
    image, start, size = {}, {}, {}
    defs = {}
    addr = 0
    for name in LOADED:
        if name == '.bss':
            start['.sbss'] = addr
            for sym, alignment, sz in small:
                addr = defs[sym] = align(addr, alignment)
                addr += sz
            size['.sbss'] = addr - start['.sbss']
            # the alignment of the section: the largest of its symbols', at least a word
            sbss_align = max([4] + [alignment for _, alignment, _ in small])
        addr = start[name] = align(addr, 16)
        image[name] = bytearray()
        for ob in objs:
            i = ob.index(name)
            if i is None:
                continue
            addr = align(addr, max(ob.sh[i].addralign, 16))
            image[name] += bytes(addr - start[name] - len(image[name]))
            ob.base[i] = addr
            image[name] += ob.contents(i)
            addr = align(addr + ob.sh[i].size, 16)
            image[name] += bytes(addr - start[name] - len(image[name]))
        if name == '.bss':
            for sym, alignment, sz in large:
                addr = defs[sym] = align(addr, alignment)
                addr += sz
        size[name] = addr - start[name]
    # symbols
    for ob in objs:
        for name, value, bind, shndx, _ in ob.syms:
            if bind == STB_GLOBAL and SHN_UNDEF < shndx < SHN_LORESERVE:
                if name in defs:
                    sys.exit(f'error: {name} defined twice')
                defs[name] = ob.base[shndx] + value
    # the symbols a linker script defines, unless an object does: gp, the bounds
    # of the text, the end of the bss
    linker = {'_gp': start['.data'] + size['.data'] + GP_OFFSET, '_ftext': start['.text'],
              '_etext': start['.text'] + size['.text'], '_end': start['.bss'] + size['.bss']}
    for name, value in linker.items():
        defs.setdefault(name, value)
    rels = relocate(objs, image, start, defs)
    return types.SimpleNamespace(image=image, size=size, start=start, defs=defs, rels=rels,
                                 sbss_align=sbss_align)


def relocate(objs, image, start, defs):
    """Applies the objects' relocations to the image of each section, against address 0,
    and returns them as written again for the output: (offset, type) packed, by section,
    in the order of the objects."""
    out = {name: [] for name in RELOCATED}
    for ob in objs:
        for name in RELOCATED:
            i = ob.index(name)
            if i is None:
                continue
            sec = image[name]
            pending = []
            for off, typ, symi in ob.relocs(i):
                sname, value, bind, shndx, _ = ob.syms[symi]
                if shndx in (SHN_UNDEF, SHN_COMMON):
                    if sname not in defs:
                        sys.exit(f'error: {ob.path}: {sname} undefined')
                    s = defs[sname]
                elif shndx not in ob.base:
                    sys.exit(f'error: {ob.path}: relocation against {sname or shndx}, '
                             'not in a loaded section')
                else:
                    s = ob.base[shndx] + value
                p = ob.base[i] + off - start[name]
                word, = struct.unpack_from('<I', sec, p)
                if typ == R_MIPS_32:
                    word = (word + s) & 0xffffffff
                elif typ == R_MIPS_26:
                    word = word & 0xfc000000 | ((word & 0x3ffffff) * 4 + s) >> 2 & 0x3ffffff
                elif typ == R_MIPS_GPREL16:
                    # Both addresses move with the module. No runtime relocation remains.
                    disp = (word & 0xffff ^ 0x8000) - 0x8000
                    disp += s - defs['_gp']
                    if not -32768 <= disp < 32768:
                        sys.exit(f'error: {ob.path}: {sname} out of gp range')
                    struct.pack_into('<I', sec, p, word & 0xffff0000 | (disp & 0xffff))
                    continue
                elif typ == R_MIPS_HI16:
                    pending.append((p, s))
                elif typ == R_MIPS_LO16:
                    lo = (word & 0xffff ^ 0x8000) - 0x8000
                    for hp, hs in pending:
                        hword, = struct.unpack_from('<I', sec, hp)
                        v = ((hword & 0xffff) << 16) + lo + hs
                        struct.pack_into('<I', sec, hp, hword & 0xffff0000 | (v + 0x8000) >> 16 & 0xffff)
                    pending = []
                    word = word & 0xffff0000 | (lo + s) & 0xffff
                else:
                    sys.exit(f'error: {ob.path}: relocation type {typ}')
                struct.pack_into('<I', sec, p, word)
                out[name].append(struct.pack('<2I', ob.base[i] + off, typ))
            if pending:
                sys.exit(f'error: {ob.path}: R_MIPS_HI16 without R_MIPS_LO16')
    return out


def iopmod(m):
    """The .iopmod section, from the ModuleInfo "Module": { name, version }."""
    if 'start' not in m.defs:
        sys.exit('error: start undefined')
    if 'Module' not in m.defs:
        mod, version, name = elf.NO_MODULE_INFO, 0, b''
    else:
        mod = m.defs['Module']
        section = '.sdata' if mod >= m.start['.sdata'] else '.data'
        name_addr, version = struct.unpack_from('<IH', m.image[section], mod - m.start[section])
        for sec in ('.rodata', '.data', '.text'):
            if m.start[sec] <= name_addr < m.start[sec] + m.size[sec]:
                buf = m.image[sec][name_addr - m.start[sec]:]
                name = bytes(buf[:buf.index(b'\0')])
                break
        else:
            sys.exit('error: the name of Module is not in the module')
    end_data = m.start['.sdata'] + m.size['.sdata']
    return elf.IOPMOD.pack(mod, m.defs['start'], m.defs['_gp'], m.size['.text'], end_data - m.size['.text'],
                           m.start['.bss'] + m.size['.bss'] - end_data, version) + name + b'\0'


def write(path, m, pad=False):
    mod = iopmod(m)
    start, size, rels = m.start, m.size, m.rels
    # .sdata only where there is one, a relocation section only for a section that has
    # relocations (.rel.rodata for the jump tables of a switch), .sbss only where there is one
    sections = [n for n in RELOCATED if n != '.sdata' or size[n]]
    alloc, rw, rx = SHF_ALLOC, SHF_ALLOC | SHF_WRITE, SHF_ALLOC | SHF_EXECINSTR
    flags = {'.text': rx, '.rodata': alloc, '.data': rw, '.sdata': rw | SHF_MIPS_GPREL}
    # The section headers, in order: the name, then a function of the rest of the header
    # (type, flags, address, offset, size, link, info, alignment, entry size), called once
    # the file is laid out.
    headers = [('', lambda: (0,) * 9),
               ('.iopmod', lambda: (SHT_IOPMOD, 0, 0, mod_off, len(mod), 0, 0, 4, 0))]
    for name in sections:
        headers.append((name, lambda name=name: (SHT_PROGBITS, flags[name], start[name], offs[name],
                                                 size[name], 0, 0, 16, 0)))
        if rels[name]:
            headers.append(('.rel' + name, lambda name=name: (SHT_REL, 0, 0, reloff[name], 8 * len(rels[name]),
                                                              index['.symtab'], index[name], 4, 8)))
    if size['.sbss']:
        headers.append(('.sbss', lambda: (SHT_NOBITS, rw | SHF_MIPS_GPREL, start['.sbss'], offs['.bss'],
                                          size['.sbss'], 0, 0, m.sbss_align, 0)))
    headers += [
        ('.bss', lambda: (SHT_NOBITS, rw, start['.bss'], offs['.bss'], size['.bss'], 0, 0, 16, 0)),
        ('.shstrtab', lambda: (SHT_STRTAB, 0, 0, shstr_off, len(shstr), 0, 0, 1, 0)),
        # the null symbol only, the first non-local one being past it
        ('.symtab', lambda: (SHT_SYMTAB, 0, 0, sym_off, 16, index['.strtab'], 1, 4, 16)),
        ('.strtab', lambda: (SHT_STRTAB, 0, 0, str_off, 1, 0, 0, 1, 0)),
    ]
    names = [name for name, _ in headers]
    index = {n: i for i, n in enumerate(names)}
    shstr = b'\0'.join(n.encode() for n in names) + b'\0'

    f = bytearray(EHDR_SIZE + 2 * PHDR_SIZE)
    mod_off = len(f)
    f += mod
    base = align(len(f), 16)                    # file offset of address 0
    offs = {}
    for name in sections:
        offs[name] = base + start[name]
        f += bytes(offs[name] - len(f))
        f += m.image[name]
    offs['.bss'] = len(f)
    shstr_off = len(f)
    f += shstr
    f += bytes(align(len(f), 4) - len(f))
    shoff = len(f)
    f += bytes(SHDR_SIZE * len(names))
    reloff = {}
    for name in sections:
        if rels[name]:
            reloff[name] = len(f)
            f += b''.join(rels[name])
    sym_off = len(f)
    f += bytes(16)
    str_off = len(f)
    f += b'\0'
    end_data = start['.sdata'] + size['.sdata']
    struct.pack_into('<16sHHIIIIIHHHHHH', f, 0, b'\x7fELF\x01\x01\x01' + bytes(9),
                     ET_SCE_IOPRELEXEC, EM_MIPS, EV_CURRENT, m.defs['start'], EHDR_SIZE, shoff,
                     EF_MIPS_NOREORDER, EHDR_SIZE, PHDR_SIZE, 2, SHDR_SIZE, len(names),
                     index['.shstrtab'])
    # The program header reserves at least a word for the version and name.
    mod_size = max(len(mod), struct.calcsize('<7I'))
    struct.pack_into('<8I', f, EHDR_SIZE, PT_IOPMOD, mod_off, 0, 0, mod_size, 0, PF_R, 4)
    struct.pack_into('<8I', f, EHDR_SIZE + PHDR_SIZE, PT_LOAD, offs['.text'], 0, 0, end_data,
                     start['.bss'] + size['.bss'], PF_RWX, 16)
    for i, (name, rest) in enumerate(headers):
        stroff = shstr.index(b'\0' + name.encode() + b'\0') + 1 if name else 0
        struct.pack_into('<10I', f, shoff + SHDR_SIZE * i, stroff, *rest())
    if pad:
        f += bytes(align(len(f), 16) - len(f))
    open(path, 'wb').write(f)


def write_map(path, objs):
    """The functions of the module: address, size, name and object, one a line; a function
    its object marks with a symbol <name>.NON_MATCHING (INCLUDE_ASM) ends its line with
    nonmatching."""
    lines = []
    for ob in objs:
        marked = {s[0] for s in ob.syms}
        for (name, value, _, shndx, size), typ in zip(ob.syms, ob.types):
            if typ == STT_FUNC and size and shndx in ob.base:
                mark = ' nonmatching' if name + '.NON_MATCHING' in marked else ''
                lines.append((ob.base[shndx] + value, size, name, ob.path + mark))
    with open(path, 'w') as f:
        for addr, size, name, obj in sorted(lines):
            f.write(f'{addr:08x} {size:6} {name} {obj}\n')


def main():
    p = argparse.ArgumentParser(description='Link relocatable objects into an IOP module.')
    p.add_argument('--pad', action='store_true', help='pad the file to a multiple of 16 bytes')
    p.add_argument('-G', type=int, default=GP_SIZE, dest='gp_size', metavar='size',
                   help='the largest common symbol put in .sbss')
    p.add_argument('out')
    p.add_argument('objs', nargs='+')
    args = p.parse_args()
    objs = [Object(path) for path in args.objs]
    write(args.out, link(objs, args.gp_size), pad=args.pad)
    write_map(args.out + '.map', objs)


if __name__ == '__main__':
    main()
