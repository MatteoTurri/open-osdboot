"""krHACKen's HDD patch, in the program of the osdboot.elf that circulates.

The decrypted osdboot.elf of PSBBN 0.32 that circulates comes from krHACKen's
installation for hard disks not made by Sony, whose program differs from Sony's
in the bytes listed in PATTERNS.TXT of his ATADpatcher 0.04 (2013), entry
"PlayStation BB Navigator Version 0.32, osdboot.elf (Unpacked ELF)":

- auth_image_build does not call sys1_get_key, the RPC (0x39b) to the Sys1 driver
  that returns a 32-byte record it derives from the disk's SCE identify data:
  a nop in place of the jal, whose delay slot still loads the argument;
- in the IOP image modrt, 2 bytes of the packed stream are changed so that
  the ATAD module does not call AtaSecIdentify at start-up, after which it drops
  a disk that fails it ("This is not SCE genuine Hdd").

The image was then packed again. tools/extract.py takes the patch out of the
program it unpacks, so that the sources are compared with Sony's program.
"""
import sys

BASE = 0x01000000      # load address of the image

# address, Sony's bytes, patched bytes
PATCHES = [
    (0x01020d98, bytes.fromhex('ca82400c'), bytes.fromhex('00000000')),
    (0x010994db, bytes.fromhex('3cca'), bytes.fromhex('01c6')),
]


def unpatch(data, name):
    """Write Sony's bytes over the patched ones; any other byte there stops
    with an error."""
    data = bytearray(data)
    for addr, new, old in PATCHES:
        off = addr - BASE
        if data[off:off + len(old)] != old:
            sys.exit(f'error: {name}: 0x{addr:08x} holds {data[off:off + len(old)].hex()}, '
                     f'not {old.hex()}')
        data[off:off + len(new)] = new
    return bytes(data)
