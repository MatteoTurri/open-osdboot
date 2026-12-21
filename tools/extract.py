#!/usr/bin/env python3
"""Check the starting file and take Sony's program out of it, into build/orig/:
extract.py <file>

The file (orig/OSDBOOT.ELF or orig/osdboot.elf) is recognised by its content,
not by its name. Accepted:

- Sony's OSDBOOT.ELF of PSBBN 0.32, decrypted from the KELF OSDBOOT.XLF: the
  wrapper of src/wrapper, whose .data holds the key and then the program,
  encrypted with it (XXTEA, tools/xxtea.py);
- the osdboot.elf that circulates, decrypted: the program with krHACKen's HDD
  patch (tools/patch.py), packed with UCL NRV2E behind an unpacker
  (tools/nrv2e.py); or the one of the PSBBN Definitive Project, which embeds
  that file at file offset 0x500 inside a loader.

Writes:

  build/orig/osdboot.bin   Sony's program (memory image at 0x01000000)
  build/orig/launcher.bin  the launcher program embedded in it (runs at 0x00100000)
"""
import hashlib
import os
import struct
import sys

import nrv2e
import patch
import xxtea
from elf import Elf

OUT = 'build/orig'
SONY_SHA1 = '4157d125ad463d6c9ed1aea7fcbeb3081bef7866'       # Sony's OSDBOOT.ELF (SONY_SHA1 in the Makefile)
PACKED_SHA1 = 'd9c3886d954c0490994179ea4380b7a7ccafd1ee'     # packed, patched
DP_SHA1 = 'f650994e442b1da33999191556a2208e7b9bac16'         # the same, inside a loader
IMAGE_SHA1 = '5786610289465aae0f06ba73f65fe168806583b8'      # unpacked, patched
SONY_IMAGE_SHA1 = '95045912fb2c04f40f4fd5482f640b0364b09f1d'  # Sony's program
DP_OFFSET = 0x500
ELF_SIZE = 0xc4580
LAUNCHER = (0xf2d00, 0xff672)   # image offsets
KEY_SIZE = 16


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
    """The packed file: unpacked, then without the HDD patch."""
    entry, base, segs, at = stub_table(elf)
    if len(segs) != 1:
        sys.exit(f'error: {name}: expected one packed segment')
    dst, packed, size, src = segs[0]
    image, used = nrv2e.decompress(elf[at(base + src):], size)
    if used != packed or dst != 0x01000000 or sha1(image) != IMAGE_SHA1:
        sys.exit(f'error: {name}: the unpacked image does not match')
    return patch.unpatch(image, name)


def main():
    if len(sys.argv) != 2:
        sys.exit('usage: extract.py <file>')
    name = sys.argv[1]
    data = open(name, 'rb').read()
    h = sha1(data)
    dp = h == DP_SHA1
    if dp:
        data = data[DP_OFFSET:DP_OFFSET + ELF_SIZE]
        h = sha1(data)
    if h == SONY_SHA1:
        image = unwrap(data)
        what = "Sony's OSDBOOT.ELF, decrypted"
    elif h == PACKED_SHA1:
        image = unpack(data, name)
        what = 'the patched osdboot.elf, unpacked and without the patch'
        if dp:
            what += ", from the PSBBN Definitive Project's loader"
    else:
        sys.exit(f'error: {name}: unknown file (sha1 {h})')
    if sha1(image) != SONY_IMAGE_SHA1:
        sys.exit(f"error: {name}: the program is not Sony's")
    os.makedirs(OUT, exist_ok=True)
    open(f'{OUT}/osdboot.bin', 'wb').write(image)
    open(f'{OUT}/launcher.bin', 'wb').write(image[LAUNCHER[0]:LAUNCHER[1]])
    print(f'{name}: {what}')
    print(f'{OUT}/osdboot.bin: {len(image):#x} bytes at 0x01000000, sha1 {SONY_IMAGE_SHA1}')


if __name__ == '__main__':
    main()
