#!/usr/bin/env python3
"""Show where a build differs from the original: diff.py [osdboot|launcher]

For each program (both by default), finds where build/<name>.bin first
differs from build/orig/<name>.bin: the first function that no longer has its
size, when one has (everything after it moves, and the references to what
follows it change before it), or else the function where the first byte
differs. Symbol addresses come from build/<name>.map and, for the original,
from config/symbol_addrs*.txt. Prints a diff of the disassembly of that
function, original first; when what moved in osdboot follows the launcher
image and the launcher changed size, points to the launcher instead. Runs in
the build image (make diff).
"""
import difflib
import os
import re
import subprocess
import sys

TARGETS = {'osdboot': (0x01000000, 'config/symbol_addrs.txt'),
           'launcher': (0x00100000, 'config/symbol_addrs.launcher.txt')}
OBJDUMP = ['mipsel-linux-gnu-objdump', '-D', '-b', 'binary', '-m', 'mips:5900', '-EL',
           '-M', 'reg-names=numeric']

SECTION_RE = re.compile(r'^ (?:\S+)?\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(build/\S+\.o)\b')
SYMBOL_RE = re.compile(r'^\s+0x([0-9a-f]+)\s+([A-Za-z_]\w*)$')
INSN_RE = re.compile(r'^\s*([0-9a-f]+):\s+[0-9a-f]{8}\s+(.*)$')


def read_map(path, vram, size):
    """[(start, end, object)] of the input sections and [(address, name)] of the
    symbols that lie in the program, both sorted."""
    sections, symbols = [], []
    for line in open(path):
        m = SECTION_RE.match(line)
        if m:
            start, length = int(m.group(1), 16), int(m.group(2), 16)
            if length and vram <= start < vram + size:
                sections.append((start, start + length, m.group(3)))
            continue
        m = SYMBOL_RE.match(line)
        if m and vram <= int(m.group(1), 16) < vram + size:
            symbols.append((int(m.group(1), 16), m.group(2)))
    return sorted(sections), sorted(set(symbols))


def original_addresses(path):
    """{name: address} of config/symbol_addrs*.txt, the original's addresses."""
    out = {}
    for line in open(path):
        m = re.match(r'\s*(\w+)\s*=\s*(0x[0-9A-Fa-f]+);', line)
        if m:
            out[m.group(1)] = int(m.group(2), 16)
    return out


def disasm(path, vram, start, stop):
    out = subprocess.run(OBJDUMP + [f'--adjust-vma={vram:#x}', f'--start-address={start:#x}',
                                    f'--stop-address={stop:#x}', path],
                         capture_output=True, text=True, check=True).stdout
    return [f'{int(m.group(1), 16):08x}  {m.group(2)}'
            for m in map(INSN_RE.match, out.splitlines()) if m]


def compare(name, vram, symbol_file):
    built = open(f'build/{name}.bin', 'rb').read()
    orig = open(f'build/orig/{name}.bin', 'rb').read()
    if built == orig:
        print(f'{name}: identical')
        return True
    print(f'{name}: {len(built):#x} bytes built, {len(orig):#x} in the original')
    sections, symbols = read_map(f'build/{name}.map', vram, max(len(orig), len(built)))
    known = original_addresses(symbol_file)
    # The first symbol that has moved follows the one that changed size.
    moved = next((i for i, (a, n) in enumerate(symbols) if n in known and known[n] != a), None)
    if moved is not None and moved > 0:
        i = moved - 1
        start, sym = symbols[i]
        image = next(((s, e) for s, e, o in sections if o == 'build/assets/launcher.bin.o'), None)
        if (name == 'osdboot' and image and start < image[0] <= symbols[moved][0]
                and os.path.getsize('build/launcher.bin') != os.path.getsize('build/orig/launcher.bin')):
            print('  the launcher image no longer has its size: see the report of the launcher')
            return False
        ostart = known.get(sym, start)
        print(f'  {sym} no longer has its size: what follows it has moved')
    else:
        first = next((i for i, (a, b) in enumerate(zip(built, orig)) if a != b),
                     min(len(built), len(orig)))
        print(f'  first difference at {vram + first:#010x} (offset {first:#x})')
        i = max((k for k, (a, _) in enumerate(symbols) if a <= vram + first), default=None)
        if i is None:
            return False
        start, sym = symbols[i]
        ostart = start
    stop = symbols[i + 1][0] if i + 1 < len(symbols) else start + 0x100
    ostop = known.get(symbols[i + 1][1], stop) if i + 1 < len(symbols) else stop
    obj = next((o for s, e, o in sections if s <= start < e), '?')
    print(f'  symbol: {sym}, in {obj}')
    a = disasm(f'build/orig/{name}.bin', vram, ostart, min(ostop, ostart + 0x2000, vram + len(orig)))
    b = disasm(f'build/{name}.bin', vram, start, min(stop, start + 0x2000, vram + len(built)))
    # Compare the instructions, not their addresses, which differ once code has moved.
    strip = [line.split('  ', 1)[1] for line in a], [line.split('  ', 1)[1] for line in b]
    for line in difflib.unified_diff(*strip, 'original', 'built', n=4, lineterm=''):
        print('  ' + line)
    return False


def main():
    names = sys.argv[1:] or list(TARGETS)
    for n in names:
        if n not in TARGETS:
            sys.exit('usage: diff.py [osdboot|launcher]')
    ok = all([compare(n, *TARGETS[n]) for n in names])
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()
