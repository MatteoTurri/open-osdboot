#!/usr/bin/env python3
"""The packed image of an IOP reset image:
iopimg.py pack <out> <romdir.txt> <file>...

Writes the packed ROMDIR image the loader is linked with (src/iop/udnl/image.s):
the files of <romdir.txt>, in its order, from the files given (by name:
dmarelay.irx is DMARELAY, config/iop/modrt/IOPBTCONF is IOPBTCONF).

A reset image is an IRX loader (UDNL, src/iop/udnl) whose .data holds the
ROMDIR image of the modules, packed: a header (size, size again, key length,
a word the loader does not use), the key, then the stream XORed with the key
repeated. The loader refers to the end of the stream; the zero bytes after it,
up to a multiple of 16, pad the section. The stream is a flag word for each
group of 30 items, then the items: a set bit (from the top) is a back
reference of two bytes, a clear one a literal byte. The low two bits of the
flag word, the mode of the group, split a reference into length - 3 above and
distance - 1 below: 14 bits of distance and 2 of length in mode 0, one bit less
of distance and one more of length in each mode above.

The packer takes at each item the longest match of at least 3 bytes, the
nearest of the longest, and gives each group the mode that takes it furthest
into the data. The key is KEY.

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
The loader picks each module by the highest version among those of the boot
ROM and of the image.
"""
import datetime
import os
import re
import struct
import sys

from elf import Elf, IOPMOD, NO_MODULE_INFO, align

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
KEY = bytes(4)


# The packed image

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


def pack(rom):
    """rom packed with KEY."""
    key, keylen = KEY, len(KEY)
    m = Matcher(rom)
    n = len(rom)
    stream = bytearray()
    pos = 0
    while pos < n:
        best = None
        for mode in range(4):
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
            if best is None or p > best[2]:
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
    return struct.pack('<4I', n, n, keylen, 0) + key + stream


# The ROMDIR image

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


def record(kind, value=0, body=b''):
    return EXTINFO_WORD.pack(value, len(body), kind) + body


def comment(text):
    return record(COMMENT, body=text + bytes(align(len(text) + 1, 4) - len(text)))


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


def layout(desc, given):
    """The files of a ROMDIR image, [name, extinfo size, contents], from its
    description and the contents of the files given by name."""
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


def repack(out, desc, paths):
    given = {}
    for path in paths:
        name = module_name(os.path.splitext(os.path.basename(path))[0])
        if name in given:
            sys.exit(f'error: {name} given twice')
        given[name] = open(path, 'rb').read()
    files = layout(read_layout(desc), given)
    os.makedirs(os.path.dirname(out) or '.', exist_ok=True)
    open(out, 'wb').write(pack(romdir_image(files)))


def main():
    if len(sys.argv) >= 4 and sys.argv[1] == 'pack':
        repack(sys.argv[2], sys.argv[3], sys.argv[4:])
    else:
        sys.exit('usage: iopimg.py pack <out> <romdir.txt> <file>...')


if __name__ == '__main__':
    main()
