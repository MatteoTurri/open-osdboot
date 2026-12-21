#!/usr/bin/env python3
"""Write the SBIOS file from its link: sbios.py <out.bin> <sbios.elf> <sbios.o>

The SBIOS is the EE code the Linux kernel calls through the table at its start.
ld_boot copies it to the top of memory and relocates it there (src/boot/reloc.c),
so the file keeps its relocations: a header of five words (its own size, the
offset of the relocations, their number counting the final zero entry, the
offset and the size of the image), the relocations as (offset, type) pairs
against address 0, and the image.

sbios.o is the relocatable object ld makes of the sources (ld -r), sbios.elf
the SBIOS ld links from it at 0 (config/sbios.ld). The image is that of
sbios.elf: its allocated sections from 0 to the end of the last, those without
contents (.bss) as zeros, as objcopy -O binary writes them. The relocations
are those ld kept in sbios.o, section by section in the order of the file and
in ld's order within each: the offset of each in its section, plus the address
of that section in sbios.elf, and its type. The loader pairs each R_MIPS_HI16
with the next R_MIPS_LO16, before another R_MIPS_HI16, and knows no other
types than these and R_MIPS_32 and R_MIPS_26: a link that does not fit is
refused.
"""
import struct
import sys

from elf import Elf, SHF_ALLOC, SHT_NOBITS, SHT_REL, R_MIPS_32, R_MIPS_26, R_MIPS_HI16, R_MIPS_LO16

HEADER = '<5I'


def image(elf):
    alloc = [sh for sh in elf.sh if sh.flags & SHF_ALLOC and sh.size]
    out = bytearray(max(sh.addr + sh.size for sh in alloc))
    for sh in alloc:
        if sh.type != SHT_NOBITS:
            out[sh.addr:sh.addr + sh.size] = elf.data[sh.offset:sh.offset + sh.size]
    return out


def relocations(obj, elf):
    rels = []
    for sh in obj.sh:
        if sh.type != SHT_REL:
            continue
        name = obj.names[sh.info]
        sec = elf.index(name)
        if sec is None or elf.sh[sec].size != obj.sh[sh.info].size:
            sys.exit(f'error: {name} of the relocatable object is not the {name} of the link')
        rels += [(elf.sh[sec].addr + off, typ) for off, typ, _ in obj.relocs(sh.info)]
    return rels


def check(rels):
    """Each R_MIPS_HI16 followed by its R_MIPS_LO16 before the next R_MIPS_HI16, as the
    loader reads them."""
    hi = None
    for off, typ in rels:
        if typ not in (R_MIPS_32, R_MIPS_26, R_MIPS_HI16, R_MIPS_LO16):
            sys.exit(f'error: relocation type {typ} at {off:#x}')
        if typ == R_MIPS_HI16 and hi is None:
            hi = off
        elif typ == R_MIPS_HI16:
            sys.exit(f'error: R_MIPS_HI16 at {hi:#x} not followed by its R_MIPS_LO16')
        elif typ == R_MIPS_LO16:
            if hi is None:
                sys.exit(f'error: R_MIPS_LO16 at {off:#x} without a R_MIPS_HI16 before it')
            hi = None
    if hi is not None:
        sys.exit(f'error: R_MIPS_HI16 at {hi:#x} not followed by its R_MIPS_LO16')


def write(path, img, rels):
    check(rels)
    rels = rels + [(0, 0)]
    head = struct.calcsize(HEADER)
    img_off = head + 8 * len(rels)
    f = struct.pack(HEADER, head, head, len(rels), img_off, len(img))
    open(path, 'wb').write(f + b''.join(struct.pack('<2I', *r) for r in rels) + img)


def main():
    if len(sys.argv) != 4:
        sys.exit('usage: sbios.py <out.bin> <sbios.elf> <sbios.o>')
    elf, obj = (Elf(open(path, 'rb').read()) for path in sys.argv[2:4])
    write(sys.argv[1], image(elf), relocations(obj, elf))


if __name__ == '__main__':
    main()
