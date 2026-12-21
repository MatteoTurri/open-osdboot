#!/usr/bin/env python3
"""Take the bitmaps of the font built in out of an original osdboot:
extract.py <file> <out>

The file (orig/OSDBOOT.ELF or orig/osdboot.elf) is recognised by its content,
not by its name. Accepted:

- Sony's OSDBOOT.ELF of PSBBN 0.32, decrypted from the KELF OSDBOOT.XLF: the
  wrapper of src/wrapper, whose .data holds the key and then the program,
  encrypted with it (XXTEA, tools/xxtea.py);
- the osdboot.elf that circulates, decrypted: the program with krHACKen's HDD
  patch, packed with UCL NRV2E behind an unpacker (tools/nrv2e.py); or the one
  of the PSBBN Definitive Project, which embeds that file at file offset 0x500
  inside a loader.

<out> gets the bitmaps (font_space, font_question and font_logo of
src/gfx/font.c, one after the other), the same in all of them.
"""
import hashlib
import os
import struct
import sys

import nrv2e
import xxtea
from elf import Elf

SONY_SHA1 = '4157d125ad463d6c9ed1aea7fcbeb3081bef7866'       # Sony's OSDBOOT.ELF
PACKED_SHA1 = 'd9c3886d954c0490994179ea4380b7a7ccafd1ee'     # packed, patched
DP_SHA1 = 'f650994e442b1da33999191556a2208e7b9bac16'         # the same, inside a loader
DP_OFFSET = 0x500
ELF_SIZE = 0xc4580
KEY_SIZE = 16
FONT = (0x47278, 0x4d710)       # offsets in the program (loaded at 0x01000000)
FONT_SHA1 = '49aae1546a0ee5689abea676906219cefe3d1cb0'


def sha1(b):
    return hashlib.sha1(b).hexdigest()


def unwrap(data):
    """Sony's file: the key, then the program, in the wrapper's .data."""
    data = Elf(data).contents('.data')
    return xxtea.decrypt(data[KEY_SIZE:], data[:KEY_SIZE])


def stub_table(elf):
    """The unpacker's segment table: (entry, src base, [(dst, packed, size, src offset)])."""
    phoff, = struct.unpack_from('<I', elf, 0x1c)
    phnum, = struct.unpack_from('<H', elf, 0x2c)
    loads = [struct.unpack_from('<6I', elf, phoff + 32 * i) for i in range(phnum)]
    gp = 0x1085f0                      # the stub's _gp

    def at(va):
        for typ, off, vaddr, _, filesz, _ in loads:
            if typ == 1 and vaddr <= va < vaddr + filesz:
                return va - vaddr + off
        raise ValueError(f'{va:#x} is not in the file')
    entry, base, count = struct.unpack_from('<3I', elf, at(gp - 0x7ff0))
    segs = [struct.unpack_from('<4I', elf, at(gp - 0x7ff0) + 0xc + 16 * i) for i in range(count)]
    return entry, base, segs, at


def unpack(elf, name):
    """The packed file, unpacked."""
    entry, base, segs, at = stub_table(elf)
    if len(segs) != 1:
        sys.exit(f'error: {name}: expected one packed segment')
    dst, packed, size, src = segs[0]
    image, used = nrv2e.decompress(elf[at(base + src):], size)
    if used != packed or dst != 0x01000000:
        sys.exit(f'error: {name}: the packed image does not unpack')
    return image


def main():
    if len(sys.argv) != 3:
        sys.exit('usage: extract.py <file> <out>')
    name, out = sys.argv[1:]
    data = open(name, 'rb').read()
    h = sha1(data)
    if h == DP_SHA1:
        data = data[DP_OFFSET:DP_OFFSET + ELF_SIZE]
        h = sha1(data)
    if h == SONY_SHA1:
        image = unwrap(data)
    elif h == PACKED_SHA1:
        image = unpack(data, name)
    else:
        sys.exit(f'error: {name}: unknown file (sha1 {h})')
    font = image[FONT[0]:FONT[1]]
    if sha1(font) != FONT_SHA1:
        sys.exit(f'error: {name}: the font is not where it should be')
    os.makedirs(os.path.dirname(out) or '.', exist_ok=True)
    open(out, 'wb').write(font)
    print(f'{name}: font bitmaps in {out}')


if __name__ == '__main__':
    main()
