#!/usr/bin/env python3
"""The IOP reset images of osdboot.

  iopimg.py extract <out dir>
      take the reset images, and the IOP modules this project rebuilds out of
      them, out of build/orig/osdboot.bin
  iopimg.py pack <out> <image> <romdir.txt> <file>...
      write the packed image of the reset image <image> again, for the loader
      to be linked with (src/iop/udnl/image.s): the files of <romdir.txt>, in
      its order, from the files given (by name: dmarelay.irx is DMARELAY,
      config/iop/modrt/IOPBTCONF is IOPBTCONF)

A reset image is an IRX loader (UDNL, src/iop/udnl) whose .data holds the
ROMDIR image of the modules, packed: a header (size, size again, key length,
a word whose last three bytes are the first three of the key), the key, then
the stream XORed with the key repeated. The loader refers to the end of the
stream; the zero bytes after it, up to a multiple of 16, pad the section.
The stream is a flag word for each group of 30 items, then the items: a set
bit (from the top) is a back reference of two bytes, a clear one a literal
byte. The low two bits of the flag word, the mode of the group, split a
reference into length - 3 above and distance - 1 below: 14 bits of distance
and 2 of length in mode 0, one bit less of distance and one more of length in
each mode above.

The packer takes at each item the longest match of at least 3 bytes, the
nearest of the longest, and gives each group the mode that takes it furthest
into the data, trying 0, 3, 2, 1 in that order; at the end of the data, of
the modes that reach it, the one with fewest items. The key looks random: the
two images use the same 299 bytes in another order.

The ROMDIR image holds RESET (empty), ROMDIR (the table of the files), EXTINFO
(the records of each file in turn), IOPBTCONF (the list of modules the loader
starts) and the modules. Each file's records are words of a value (16 bits),
the length of the body after the word (8) and a type (8): its date (type 1,
a body of the date in BCD, yyyymmdd), its version (type 2, in the value) and
its comment (type 3, a body of the text, NUL-terminated and padded to a
word), in that order, each where the file has one. <romdir.txt> gives the
files in order, the date of each, and the version of a module whose image
does not take it from the module's ModuleInfo; a module's comment is the
name of its ModuleInfo, and a module without one (BBSYS102) has only a date.
ROMDIR's comment, the build stamp of the image, the key and the fourth word of
the header are taken from <image>.
"""
import datetime
import hashlib
import os
import re
import struct
import sys

from elf import Elf, IOPMOD, NO_MODULE_INFO, align

IMAGE = 'build/orig/osdboot.bin'
IMAGES = {                      # image offsets, as the subsegments of config/osdboot.yaml
    'modrt': (0x63b30, 0xa6e30),        # the image osdboot runs with
    'modlinux': (0xa6e30, 0xf2c60),     # the image loaded before Linux
}
MODULES = {                     # name: sha1
    'ATAD': '63b4daf41e5c1952ff402f5d8972df11fd9c59ca',
    'BBSYS101': 'd9b2548b806e869bcef2be9b0104691bb8d3eb82',
    'BBSYS102': '44b34eb0ceef2d6728023757f168bd34a5caf354',
    'BBSYS103': '388b6a5ae643790c591d247871b8f77bc05f8cba',
    'DEV9': '157558bb3d7cce619504e7e3c52e2e0438efb85c',
    'EESYNC': 'd3b9cc7c4f4a777292f83051c60a6b162a892c5b',
    'EESYNC2': 'd17c5b7a5f85aac13e098578ea270ceb109f0dbe',
    'FILEIO': '622a53222664a67b469e355c75fcf3d2f2373726',
    'HDD': 'c90442ba00928f044b2489f8dba241487df62b8b',
    'IOMAN': 'dc0b6082b1bf318c7dedb39188edc18913419399',
    'LOADCORE': '845e7b96c5958ef627037b31f03c9016cd230fb7',
    'PFS': '9eeed271fa3d712f7caa0cd0273f98ae86a3d394',
    'USBD': '01b7279254e8f66deea53eaff30d1547edcfe032',
    'USBKB': '982e7d402421d9e22bed825d3e6fdffc5b24a1ea',
    'LOADFILE': 'df05bfc7632aa235dcd760dd5670952ecd78e61f',
    'MODLOAD': 'b20ab0a527f14fa6d6d3efde8a6b010364b9498f',
    'ROMDRV': '58876e830dc8f21b3602195033e66784c5e6949e',
    'SIFCMD': '3a8b26215a0551235a6c5a4ef592846879cbf9fb',
    'SIFMAN': '0153a82d545167d0bd5565896da43c2998068753',
    'SIO2MAN': '7ccd2f951dd31639c8f397822d9cc8e834bc70f5',
    'STDIO': 'a4970220d46fd5f3768cdd028b36ebb5a6b501e0',
    'SYSCLIB': '2ed7f3b4e40ef31236b330f792ba21038ff0876e',
    'THREADMAN': 'f062ab90ba6702800e24d81283b6fd3be6ed52c6',
    'TIMEMANI': '639e9af81132c995d6ddd104c746ae1885a66caf',
    'CDVDFSV_227': '3b57101adbd46f4d7af6bdf27f00540def68439e',
    'CDVDFSV_232': 'e2c78dafd494fc0153389ef8173e588332593548',
    'CDVDMAN_227': 'c4315b5f5fb935d246cede223f6cbe54a59ee5c2',
    'CDVDMAN_232': 'd101c84464418a0078eeca0d4a325ae06467abb9',
    'CDVDSTM': 'ac5c45332185dd05e9abb0ef20274f8210dc2b07',
    'DMARELAY': '128285ecc3c0de88bab2fa05a021ba4a9307687a',
    'IOPINTR': 'd9e54dde7e9927631ab029f137bf204708650098',
    'RMMAN': 'fc45e11a4d6bc2c1e4c73e3ae22e4aaeb321fb84',
    'RMMAN2': '47c5c8d40feb4fa180b2490bf38efef728769452',
    'MCMAN_226': '68e3063d9a5e05de6c0e8a585b31f85b7417e244',
    'MCMAN_227': '1bd9b09f22769f8fa1399f99222f1fc03f6176ad',
    'MCSERV_214': '88cda6dd1f0e0d9f26faae934fc46d30f4f3b12a',
    'MCSERV_215': '180e12456d8c1eeb6f890f54fc041a4a8cb886ec',
    'OSDSDRDRV': '8008be478be596d3721087498e765575f6d65c4e',
    'MODHSYN': '13640c6a007b5ecd147e31d734b4a824d70261d2',
    'MODMIDI': 'ed84fe3920c52a200478e6295a5d8165f5714ffc',
    'LIBSD': '8fc35c9bfad8031469d0514ca2e1eeb96e02406b',
    'PADMAN': '3221207e9af13a8a491008f2ec0189a6b4342293',
}
# the packed image
HEADER = 16                     # size, size, key length, a word
GROUP = 30                      # items per flag word: its 32 bits less the two of the mode
REF = 0x80000000                # the flag of the next item: a reference
MIN_MATCH = 3                   # the shortest reference
DIST_BITS = 14                  # bits of distance in mode 0, one less in each mode above
ALIGN = 16                      # of the files of the ROMDIR
ROMDIR_ENTRY = struct.Struct('<10sHI')     # name, size of its extended information, size
ROMDIR_NAME = 10                            # the longest name of a file
EXTINFO_WORD = struct.Struct('<HBB')        # value, length of the body, type
DATE, VERSION, COMMENT = 1, 2, 3            # the types of an EXTINFO record
MADE = ('RESET', 'ROMDIR', 'EXTINFO')       # the files of an image made here


# The packed image

def expand(data):
    """The ROMDIR image of the packed .data of a reset image."""
    size, length, keylen, _ = struct.unpack_from('<4I', data)
    key = data[HEADER:HEADER + keylen]
    pos = HEADER + keylen
    out = bytearray()
    count = flags = 0

    def byte():
        nonlocal pos
        b = data[pos] ^ key[(pos - HEADER - keylen) % keylen]
        pos += 1
        return b
    while len(out) < length:
        if count == 0:
            count = GROUP
            flags = byte() << 24 | byte() << 16 | byte() << 8 | byte()
            shift = DIST_BITS - (flags & 3)
            mask = (1 << shift) - 1
        b = byte()
        if flags & REF:
            ref = b << 8 | byte()
            src = len(out) - (ref & mask) - 1
            for i in range((ref >> shift) + MIN_MATCH):
                out.append(out[src + i])
        else:
            out.append(b)
        count -= 1
        flags = flags << 1 & 0xffffffff
    if len(out) != size:
        sys.exit('error: the ROMDIR image has the wrong size')
    return bytes(out)


class Matcher:
    """Longest matches in data, through chains of the earlier places of each
    three bytes."""

    def __init__(self, data):
        self.data = data
        self.chains = {}
        self.index = []
        for i in range(len(data) - MIN_MATCH + 1):
            chain = self.chains.setdefault(data[i:i + MIN_MATCH], [])
            self.index.append(len(chain))
            chain.append(i)

    def match(self, pos, window, longest):
        """(length, distance) of the longest match at pos, the nearest of them."""
        data = self.data
        n = len(data)
        if pos + MIN_MATCH > n:
            return 0, 0
        chain = self.chains[data[pos:pos + MIN_MATCH]]
        limit = min(longest, n - pos)
        best = dist = 0
        for j in range(self.index[pos] - 1, -1, -1):
            src = chain[j]
            if pos - src > window:
                break
            length = MIN_MATCH
            while length < limit and data[src + length] == data[pos + length]:
                length += 1
            if length > best:
                best, dist = length, pos - src
                if length == limit:
                    break
        return best, dist


def pack(rom, header):
    """rom packed with the key and the fourth word of header, an image
    packed the same way."""
    keylen, hdr_word = struct.unpack_from('<2I', header, 8)
    key = header[HEADER:HEADER + keylen]
    m = Matcher(rom)
    n = len(rom)
    stream = bytearray()
    pos = 0
    while pos < n:
        best = None
        for mode in (0, 3, 2, 1):
            window = 1 << (DIST_BITS - mode)
            longest = (1 << (2 + mode)) - 1 + MIN_MATCH
            items, p = [], pos
            while len(items) < GROUP and p < n:
                length, dist = m.match(p, window, longest)
                if length >= MIN_MATCH:
                    items.append((length, dist))
                    p += length
                else:
                    items.append(rom[p])
                    p += 1
            if best is None or p > best[2] or p == n == best[2] and len(items) < len(best[1]):
                best = mode, items, p
        mode, items, pos = best
        flags = mode
        body = bytearray()
        for i, item in enumerate(items):
            if isinstance(item, tuple):
                flags |= REF >> i
                body += struct.pack('>H', item[0] - MIN_MATCH << DIST_BITS - mode | item[1] - 1)
            else:
                body.append(item)
        stream += struct.pack('>I', flags) + body
    stream = bytes(b ^ key[i % keylen] for i, b in enumerate(stream))
    return struct.pack('<4I', n, n, keylen, hdr_word) + key + stream


# The ROMDIR image

def romdir(rom):
    """The files of a ROMDIR image: [name, extinfo size, contents]."""
    entries, off, pos = [], 0, 0
    while rom[off:off + ROMDIR_NAME] != bytes(ROMDIR_NAME):
        name, ext, size = ROMDIR_ENTRY.unpack_from(rom, off)
        entries.append([name.rstrip(b'\0').decode(), ext, rom[pos:pos + size]])
        off += ROMDIR_ENTRY.size
        pos = align(pos + size, ALIGN)
    return entries


def romdir_image(files):
    """The ROMDIR image of files, [name, extinfo size, contents], its table
    (ROMDIR) made again."""
    size = ROMDIR_ENTRY.size * (len(files) + 1)     # with the zero entry that ends it
    table = b''.join(ROMDIR_ENTRY.pack(name.encode(), ext, size if name == 'ROMDIR' else len(data))
                     for name, ext, data in files) + bytes(ROMDIR_ENTRY.size)
    out = bytearray()
    for name, ext, data in files:
        out += bytes(align(len(out), ALIGN) - len(out))
        out += table if name == 'ROMDIR' else data
    return bytes(out)


def records(ext):
    """The EXTINFO records of a file: [(type, value, body)]."""
    out, off = [], 0
    while off < len(ext):
        value, length, kind = EXTINFO_WORD.unpack_from(ext, off)
        off += EXTINFO_WORD.size
        out.append((kind, value, ext[off:off + length]))
        off += length
    return out


def record(kind, value=0, body=b''):
    return EXTINFO_WORD.pack(value, len(body), kind) + body


def comment(text):
    return record(COMMENT, body=text + bytes(align(len(text) + 1, 4) - len(text)))


def stamp(files):
    """The comment of ROMDIR in the EXTINFO of the files of an image."""
    extinfo = next(data for name, _, data in files if name == 'EXTINFO')
    off = 0
    for name, ext, _ in files:
        if name == 'ROMDIR':
            for kind, _, body in records(extinfo[off:off + ext]):
                if kind == COMMENT:
                    return body.split(b'\0', 1)[0]
        off += ext
    sys.exit('error: the image has no comment for ROMDIR')


def module_info(data):
    """(version, name) of the ModuleInfo of an IOP module, None without one."""
    iopmod = Elf(data).contents('.iopmod')
    module, *_, version = IOPMOD.unpack_from(iopmod)
    if module == NO_MODULE_INFO:
        return None
    return version, iopmod[IOPMOD.size:].split(b'\0', 1)[0]


def read_layout(path):
    """The files of a description of a ROMDIR image: [(name, date, version)],
    date and version None where not given."""
    out, seen = [], set()
    for n, line in enumerate(open(path), 1):
        fields = line.split('#', 1)[0].split()
        if not fields:
            continue
        if len(fields) > 3:
            sys.exit(f'{path}:{n}: error: name, date and version expected')
        name, date, version = (fields + [None, None])[:3]
        if len(name) > ROMDIR_NAME:
            sys.exit(f'{path}:{n}: error: {name}: a name has at most {ROMDIR_NAME} characters')
        if name in seen:
            sys.exit(f'{path}:{n}: error: {name} listed twice')
        seen.add(name)
        if date is not None:
            try:
                if not re.fullmatch(r'\d{4}-\d{2}-\d{2}', date):
                    raise ValueError
                datetime.date.fromisoformat(date)
            except ValueError:
                sys.exit(f'{path}:{n}: error: the date is yyyy-mm-dd')
            date = int(date.replace('-', ''), 16)
        if version is not None:
            m = re.fullmatch(r'(\d+)\.(\d\d)', version)
            if not m or int(m[1]) > 255:
                sys.exit(f'{path}:{n}: error: the version is major.minor, as 2.00')
            version = int(m[1]) << 8 | int(m[2])
        out.append((name, date, version))
    return out


def layout(desc, given, build_stamp):
    """The files of a ROMDIR image, [name, extinfo size, contents], from its
    description, the contents of the files given by name and the build stamp."""
    if [d[0] for d in desc[:len(MADE)]] != list(MADE):
        sys.exit(f'error: the files start with {", ".join(MADE)}')
    files, extinfo = [], b''
    for name, date, version in desc:
        if name in MADE:
            data = b''
        elif name in given:
            data = given.pop(name)
        else:
            sys.exit(f'error: no file given for {name}')
        ext = b'' if date is None else record(DATE, body=struct.pack('<I', date))
        if name == 'ROMDIR':
            ext += comment(build_stamp)
        info = module_info(data) if data[:4] == b'\x7fELF' else None
        if info is not None:
            ext += record(VERSION, info[0] if version is None else version) + comment(info[1])
        elif version is not None:
            sys.exit(f'error: {name} has no ModuleInfo to give a version to')
        files.append([name, len(ext), data])
        extinfo += ext
    if given:
        sys.exit(f'error: not in the description: {", ".join(given)}')
    for f in files:
        if f[0] == 'EXTINFO':
            f[2] = extinfo
    return files


# Commands

def module_name(stem):
    """Versioned builds such as mcserv_214.irx share the ROMDIR name MCSERV."""
    name, sep, version = stem.upper().rpartition('_')
    return name if sep and version.isdigit() else stem.upper()


def extract(out):
    image = open(IMAGE, 'rb').read()
    os.makedirs(out, exist_ok=True)
    found = {}                  # sha1: contents, of every file of both images
    for img, (start, end) in IMAGES.items():
        open(os.path.join(out, img + '.bin'), 'wb').write(image[start:end])
        for _, _, data in romdir(expand(Elf(image[start:end]).contents('.data'))):
            found[hashlib.sha1(data).hexdigest()] = data
    for name, digest in MODULES.items():
        if digest not in found:
            sys.exit(f'error: {name} is in neither image')
        open(os.path.join(out, name.lower() + '.irx'), 'wb').write(found[digest])


def repack(out, image, desc, paths):
    packed = Elf(open(image, 'rb').read()).contents('.data')
    given = {}
    for path in paths:
        name = module_name(os.path.splitext(os.path.basename(path))[0])
        if name in given:
            sys.exit(f'error: {name} given twice')
        given[name] = open(path, 'rb').read()
    files = layout(read_layout(desc), given, stamp(romdir(expand(packed))))
    os.makedirs(os.path.dirname(out) or '.', exist_ok=True)
    open(out, 'wb').write(pack(romdir_image(files), packed))


def main():
    if len(sys.argv) == 3 and sys.argv[1] == 'extract':
        extract(sys.argv[2])
    elif len(sys.argv) >= 5 and sys.argv[1] == 'pack':
        repack(sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5:])
    else:
        sys.exit('usage: iopimg.py extract <out dir>\n'
                 '       iopimg.py pack <out> <image> <romdir.txt> <file>...')


if __name__ == '__main__':
    main()
