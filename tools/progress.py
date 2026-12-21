#!/usr/bin/env python3
"""Decompilation progress: a table on stdout, and with --svg the README images
(docs/progress/bars.svg and map.svg).

Functions: the reference split (expected/asm, every function as asm) is the
universe; a function is done when it is no longer asm in the working split
(asm/), that is, when its C compiles into the matching build. Hand-written
functions are left out: every function of an object built from an assembly
source in src/ (hasm and hasm_cpp subsegments). spimdisasm's own mark (on
code with syscall, eret, mfc0, ...) is not used: functions it marks that sit
in C objects (interrupt handlers, DIntr, the cache routines, stubs with an asm
statement) are compiled C.

Data: the data ranges of config/*.yaml; done when they come from C
(subsegment types .data, .rodata) or from the tool chain's crtbegin.o and
crtend.o (type o). Left out, as not data of the program:
- the images of the module sets (the IOP images and the EE image of the set
  "234") and the embedded launcher, a target of its own;
- the bitmaps of the built-in font (font_bitmaps): a Sony asset taken from
  the original file at build time and not shipped here;
- machine code copied elsewhere to run, built from sources of its own and
  embedded as bytes: the kernel patch of libkernl (srcfile, from
  src/sce/libkernl/alarm) and the IOP stub reboot.c sends to the IOP
  (lbbyee_stub, src/boot/lbbyee.s);
- the wrapper of OSDBOOT.ELF (src/wrapper), a file of its own that make
  check compares whole;
- what the linker makes: the gaps it leaves to align sections and objects
  (type pad) and the .reginfo at the end of the image (reginfo);
- the data of the assembly sources, as their code (the .data and .rodata
  subsegments named after a hasm or hasm_cpp subsegment, and the hasm_data
  ones: ld_stub, the stub copied below the Linux kernel).

The SBIOS (mod234_ee) is counted from its objects, built from the sources of
config/sbios.txt: the functions of its C objects are done when the whole
SBIOS matches, those of its assembly sources are hand-written; its data are
the .data, .sdata and .rodata of the C objects.

The IOP modules are those of the ROMDIRs of the two reset images, each
distinct module once (RESET, ROMDIR, EXTINFO and IOPBTCONF, the image's own
files, are left out), and the loader of the two images (UDNL), the same
code in both, once. A module is rebuilt when tools/iopimg.py lists it (the
loader, when build/modrt.bin is the original), which make check compares
with the one built here; its functions are those of the map tools/irx.py
writes, all done but those of its assembly sources and those kept as
assembly by INCLUDE_ASM (to do). In a
module still in progress (built, but not yet matching), a function of its build
is done where the same code, the relocated fields aside, is found in Sony's
module; the rest of Sony's code, and the modules not started, are split
into functions from the code itself (find_functions), which gives within a
function or two the count of the modules rebuilt. Their import and export
tables are not counted.
"""
import hashlib
import os
import re
import struct
import sys

import elf
import iopimg
import split

HAND = ('hasm', 'hasm_cpp')         # the subsegment types of the assembly sources of code
TARGETS = [('osdboot', 'config/osdboot.yaml', 'expected/asm', 'asm'),
           ('launcher', 'config/launcher.yaml', 'expected/asm/launcher', 'asm/launcher')]
NOT_DATA = {'modrt', 'modlinux', 'mod234_ee', 'launcher', 'font_bitmaps',
            'srcfile', 'lbbyee_stub', 'reginfo'}

FUNC_RE = re.compile(r'^nonmatching (\w+), (0x[0-9A-Fa-f]+)')
ADDR_RE = re.compile(r'/\* [0-9A-F]+ ([0-9A-F]{8}) ')

SBIOS_SRC = 'config/sbios.txt'
NOT_MODULES = {'RESET', 'ROMDIR', 'EXTINFO', 'IOPBTCONF'}

COLORS = {'done': '#3fb950', 'todo': '#4b5563', 'asm': '#21262d'}
BG, TEXT, DIM = '#0d1117', '#c9d1d9', '#8b949e'


def functions(root, skip=None):
    """{address: (name, size)} of every function in the .s files under root."""
    out = {}
    for d, dirs, files in os.walk(root):
        if skip and os.path.commonpath([d, skip]) == skip:
            continue
        for f in files:
            if not f.endswith('.s'):
                continue
            pending = None
            for line in open(os.path.join(d, f)):
                m = FUNC_RE.match(line)
                if m:
                    pending = (m.group(1), int(m.group(2), 16))
                    continue
                if pending:
                    a = ADDR_RE.search(line)
                    if a:
                        out[int(a.group(1), 16)] = pending
                        pending = None
    return out


def hand_ranges(seg, subs):
    """[(start, end)] vram ranges of the code built from assembly sources."""
    vram = seg['vram'] - seg['start']
    return [(vram + start, vram + nxt) for start, typ, _, nxt in subs if typ in HAND]


def data_ranges(subs):
    """[(name, start, end, done)] of the data subsegments of a splat config (file offsets)."""
    hand = {name for _, typ, name, _ in subs if typ in HAND}
    return [(name, start, nxt, typ.startswith('.') or typ == 'o') for start, typ, name, nxt in subs
            if typ not in ('asm', 'c', 'bss', 'pad', *split.ASM_SUFFIX) and name not in NOT_DATA
            and name not in hand and nxt > start]


def collect():
    rows = []
    for name, cfg, ref, work in TARGETS:
        seg, subs, _ = split.subsegments(split.load(cfg))
        # osdboot's tree holds the launcher's, a target of its own
        skip = 'launcher' if name == 'osdboot' else None
        universe, left = (functions(root, skip and os.path.join(root, skip)) for root in (ref, work))
        hand = hand_ranges(seg, subs)
        funcs = []
        for addr, (_, size) in sorted(universe.items()):
            state = ('asm' if any(lo <= addr < hi for lo, hi in hand)
                     else 'todo' if addr in left else 'done')
            funcs.append((addr, size, state))
        rows.append({'name': name, 'funcs': funcs, 'data': data_ranges(subs)})
    return rows


def sbios():
    """The SBIOS row: its functions from the symbols of its objects, None before the build."""
    srcs = [l.strip() for l in open(SBIOS_SRC) if l.strip() and not l.startswith('#')]
    objs = [f'build/{src}.o' for src in srcs]
    if not all(os.path.exists(o) for o in objs + ['build/mod234_ee.bin']):
        return None
    matches = open('build/mod234_ee.bin', 'rb').read() == open('assets/mod234_ee.bin', 'rb').read()
    funcs, data, base = [], [], 0
    for src, obj in zip(srcs, objs):
        hand = not src.endswith('.c')
        e = elf.Elf(open(obj, 'rb').read())
        text = e.index('.text')
        base = elf.align(base, max(e.sh[text].addralign, 1))
        for _, value, size, info, shndx in e.symbols():
            if info & 15 == elf.STT_FUNC and shndx == text and size:
                funcs.append((base + value, size, 'asm' if hand else 'done' if matches else 'todo'))
        base += e.sh[text].size
        if not hand:
            for name, sh in zip(e.names, e.sh):
                if name in ('.data', '.sdata', '.rodata') and sh.size:
                    data.append((name, 0, sh.size, matches))
    funcs.sort()
    return {'name': 'sbios', 'funcs': funcs, 'data': data}


RELOC_MASK = {elf.R_MIPS_32: 0xffffffff, elf.R_MIPS_26: 0x03ffffff, elf.R_MIPS_HI16: 0xffff,
              elf.R_MIPS_LO16: 0xffff}
JR_RA = 0x03e00008
IMPORT_MAGIC, EXPORT_MAGIC = 0x41e00000, 0x41c00000


def irx_text(data):
    """The words of an IRX's .text, and its relocations as {offset: type}."""
    e = elf.Elf(data)
    text = e.index('.text')
    if text is None or not e.sh[text].size:
        return [], {}
    words = list(struct.unpack(f'<{e.sh[text].size // 4}I', e.contents(text)))
    return words, {off: typ for off, typ, _ in e.relocs(text)}


def masked(words, rels):
    """The words with their relocated fields cleared, as bytes: code that only differs where it
    refers to other places compares equal."""
    out = [w & ~RELOC_MASK.get(rels.get(4 * i), 0) & 0xffffffff for i, w in enumerate(words)]
    return struct.pack(f'<{len(out)}I', *out)


def tables(words):
    """[(start, end)] of the import and export tables in .text."""
    out, i = [], 0
    while i < len(words):
        if words[i] in (IMPORT_MAGIC, EXPORT_MAGIC) and i + 1 < len(words) and words[i + 1] == 0:
            j = i + 5                                       # magic, link, version, the 8-byte name
            if words[i] == IMPORT_MAGIC:
                while j + 1 < len(words) and words[j] == JR_RA:
                    j += 2
                j += 2                                      # the terminating pair
            else:
                while j < len(words) and words[j]:
                    j += 1
                j += 1
            out.append((4 * i, 4 * min(j, len(words))))
            i = j
        else:
            i += 1
    return out


def find_functions(words, rels, skip):
    """[(address, size)] of the functions of an IRX's .text, outside the ranges in skip: a
    function starts at a jal target, at the address of a lui/addiu pair, or after the end of the
    one before; it ends after a jr $ra that no branch before it in the function jumps past."""
    n = len(words)
    starts = set()
    hi = None
    for i, w in enumerate(words):
        if w >> 26 == 3:                                    # jal
            starts.add((w & 0x03ffffff) << 2)
        typ = rels.get(4 * i)
        if typ == elf.R_MIPS_HI16:
            hi = (w & 0xffff) << 16
        elif typ == elf.R_MIPS_LO16 and hi is not None:
            target = (hi + ((w & 0xffff) ^ 0x8000) - 0x8000) & 0xffffffff
            if target < 4 * n and not target & 3:
                starts.add(target)
    inside = [False] * n
    for lo, hi_ in skip:
        for i in range(lo // 4, hi_ // 4):
            inside[i] = True
    funcs, cur, reach = [], None, 0
    i = 0
    while i < n:
        a = 4 * i
        if inside[i]:
            if cur is not None:
                funcs.append((cur, a - cur))
                cur = None
            i += 1
            continue
        if cur is None:
            if words[i] == 0:                               # the padding between objects
                i += 1
                continue
            cur, reach = a, a
        elif a in starts:
            funcs.append((cur, a - cur))
            cur, reach = a, a
        w = words[i]
        op, rt = w >> 26, (w >> 16) & 31
        if op in (4, 5, 6, 7, 20, 21, 22, 23) or (op == 1 and rt in (0, 1, 2, 3, 16, 17, 18, 19)):
            reach = max(reach, a + 4 + (((w & 0xffff) ^ 0x8000) - 0x8000) * 4)
        elif op == 2:                                       # j
            target = (w & 0x03ffffff) << 2
            if target not in starts:
                reach = max(reach, target)
        if w == JR_RA and reach <= a + 4:
            funcs.append((cur, a + 8 - cur))
            cur = None
            i += 2
            continue
        i += 1
    if cur is not None:
        funcs.append((cur, 4 * n - cur))
    return funcs


def module_functions(words, rels, stem, matches, path=None):
    """[(address, size, state)] of a module's functions. A module rebuilt here gives its own,
    from the map tools/irx.py writes (a function kept as assembly by INCLUDE_ASM is to do); one
    in progress, those of its build found in the original (the relocated fields aside), and the
    rest of the original as found by find_functions."""
    path = path or (f'build/{stem}.irx' if stem else None)
    built = path and os.path.exists(path) and os.path.exists(path + '.map')
    ours = []
    if built:
        for line in open(path + '.map'):
            addr, size, _, obj, *mark = line.split()
            state = 'todo' if mark else 'asm' if obj.endswith('.s.o') else 'done'
            ours.append((int(addr, 16), int(size), state))
    if built and matches:
        return ours
    skip = tables(words)
    if not built:
        state = 'done' if matches else 'todo'
        return [(a, s, state) for a, s in find_functions(words, rels, skip)]
    orig = masked(words, rels)
    mine_words, mine_rels = irx_text(open(path, 'rb').read())
    mine = masked(mine_words, mine_rels)
    found, used = [], set()
    for addr, size, state in ours:
        code, at = mine[addr:addr + size], 0
        while True:
            at = orig.find(code, at)
            if at < 0 or (not at & 3 and at not in used):
                break
            at += 1
        if at >= 0:
            used.add(at)
            found.append((at, size, state))
    covered = sorted((a, a + s) for a, s, _ in found)
    for a, s in find_functions(words, rels, skip + covered):
        found.append((a, s, 'todo'))
    return sorted(found)


def iop_modules():
    """The distinct modules of the IOP reset images, in the order of their ROMDIRs, each as a row:
    its name, image, size, whether it is rebuilt here, and its functions."""
    image = open(iopimg.IMAGE, 'rb').read()
    stems = {digest: name.lower() for name, digest in iopimg.MODULES.items()}
    seen, out = set(), []
    for img, (start, end) in iopimg.IMAGES.items():
        for name, _, data in iopimg.romdir(iopimg.expand(elf.Elf(image[start:end]).contents('.data'))):
            digest = hashlib.sha1(data).hexdigest()
            if name in NOT_MODULES or digest in seen:
                continue
            seen.add(digest)
            words, rels = irx_text(data)
            matches = digest in stems
            stem = stems.get(digest, name.lower())
            out.append({'name': name, 'image': img, 'done': matches, 'text': 4 * len(words), 'data': [],
                        'funcs': module_functions(words, rels, stem, matches)})
    # The loader of the reset images (UDNL), the same code in both: counted once, from modrt.
    start, end = iopimg.IMAGES['modrt']
    data = image[start:end]
    words, rels = irx_text(data)
    path = 'build/modrt.bin'
    matches = os.path.exists(path) and open(path, 'rb').read() == data
    out.append({'name': 'UDNL', 'image': 'modrt', 'done': matches, 'text': 4 * len(words), 'data': [],
                'funcs': module_functions(words, rels, None, matches, path)})
    names = [m['name'] for m in out]
    for m in out:
        m['label'] = m['name'] + (' (' + m['image'][3:] + ')' if names.count(m['name']) > 1 else '')
    return out


def totals(rows):
    t = {'fn': 0, 'fn_ok': 0, 'code': 0, 'code_ok': 0, 'data': 0, 'data_ok': 0}
    for r in rows:
        for _, size, state in r['funcs']:
            if state == 'asm':
                continue
            t['fn'] += 1
            t['code'] += size
            if state == 'done':
                t['fn_ok'] += 1
                t['code_ok'] += size
        for _, start, end, done in r['data']:
            t['data'] += end - start
            t['data_ok'] += (end - start) if done else 0
    return t


def pct(a, b):
    return 100 * a / b if b else 0.0


def table(rows, iop):
    print(f'{"":10} {"functions":>20}  {"code bytes":>26}  {"data bytes":>26}')
    for r in rows + [None]:
        t = totals([r] if r else rows)
        label = r['name'] if r else 'total'
        print(f'{label:10} {t["fn_ok"]:5} / {t["fn"]:5} {pct(t["fn_ok"], t["fn"]):6.2f}%  '
              f'{t["code_ok"]:8,} / {t["code"]:8,} {pct(t["code_ok"], t["code"]):6.2f}%  '
              f'{t["data_ok"]:8,} / {t["data"]:8,} {pct(t["data_ok"], t["data"]):6.2f}%')
    hand = sum(1 for r in rows for f in r['funcs'] if f[2] == 'asm')
    print(f'{"":10} plus {hand} hand-written asm functions (not counted)')
    if iop:
        print()
        print(f'{"IOP":16} {"functions":>20}  {"code bytes":>26}')
        for m in iop + [None]:
            t = totals([m] if m else iop)
            label = m['label'] + ('' if m['done'] else ' *') if m else 'total'
            print(f'{label:16} {t["fn_ok"]:5} / {t["fn"]:5} {pct(t["fn_ok"], t["fn"]):6.2f}%  '
                  f'{t["code_ok"]:8,} / {t["code"]:8,} {pct(t["code_ok"], t["code"]):6.2f}%')
        n = sum(1 for m in iop if m['done'])
        legend = '; * still to do' if n < len(iop) else ''
        print(f'{"":16} {n} of {len(iop)} modules rebuilt byte for byte{legend}')


def svg_bars(groups):
    """groups: [(heading, [(label, done, total, detail)])]."""
    w = 760
    out, y = [], 0
    for heading, bars in groups:
        y += 26
        out.append(f'<text x="110" y="{y}" fill="{DIM}" font-size="12">{heading}</text>')
        y += 8
        for label, n, d, detail in bars:
            i = len(out)
            fill = 420 * n / d if d else 0
            out += [f'<text x="100" y="{y + 14}" fill="{TEXT}" font-size="13" text-anchor="end">{label}</text>',
                    f'<clipPath id="b{i}"><rect x="110" y="{y}" width="420" height="18" rx="4"/></clipPath>',
                    f'<rect x="110" y="{y}" width="420" height="18" rx="4" fill="{COLORS["todo"]}"/>',
                    f'<rect x="110" y="{y}" width="{fill:.1f}" height="18" fill="{COLORS["done"]}" clip-path="url(#b{i})"/>',
                    f'<text x="542" y="{y + 14}" fill="{TEXT}" font-size="13">{pct(n, d):.1f}%</text>',
                    f'<text x="600" y="{y + 14}" fill="{DIM}" font-size="12">{detail}</text>']
            y += 28
    h = y + 10
    head = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}" '
            f'font-family="ui-monospace,monospace">', f'<rect width="{w}" height="{h}" fill="{BG}" rx="6"/>']
    return '\n'.join(head + out + ['</svg>']) + '\n'


def bar_groups(rows, sbios_row, iop):
    def program(t, data=True):
        bars = [('Functions', t['fn_ok'], t['fn'], f'{t["fn_ok"]:,} / {t["fn"]:,}'),
                ('Bytes', t['code_ok'], t['code'], f'{t["code_ok"]:,} / {t["code"]:,}')]
        if data:
            bars.append(('Data bytes', t['data_ok'], t['data'], f'{t["data_ok"]:,} / {t["data"]:,}'))
        return bars
    groups = [('osdboot and the launcher (EE)', program(totals(rows)))]
    if sbios_row:
        groups.append(('SBIOS, mod234_ee (EE)', program(totals([sbios_row]))))
    if iop:
        n = sum(1 for m in iop if m['done'])
        groups.append(('IOP modules of modrt and modlinux',
                       [('Modules', n, len(iop), f'{n} / {len(iop)}')] + program(totals(iop), data=False)))
    return groups


def svg_map(rows, iop):
    bpp, cols, rh, gap = 32, 640, 8, 2          # bytes per pixel, pixels per row
    x0, y = 110, 30
    body = []

    def draw(label, funcs, start, end, size, space):
        nonlocal y
        nrows = max(1, (end - start + bpp * cols - 1) // (bpp * cols))
        body.append(f'<text x="{x0 - 10}" y="{y + 8}" fill="{TEXT}" font-size="{size}" text-anchor="end">{label}</text>')
        runs = []                               # merge neighbours of the same state
        for addr, fsize, state in funcs:
            if runs and runs[-1][2] == state and runs[-1][1] + 16 >= addr:
                runs[-1][1] = max(runs[-1][1], addr + fsize)
            else:
                runs.append([addr, addr + fsize, state])
        for addr, stop, state in runs:
            p0, p1 = (addr - start) / bpp, (stop - start) / bpp
            while p0 < p1:
                row = int(p0 // cols)
                seg_end = min(p1, (row + 1) * cols)
                body.append(f'<rect x="{x0 + p0 - row * cols:.2f}" y="{y + row * (rh + gap)}" '
                            f'width="{seg_end - p0:.2f}" height="{rh}" fill="{COLORS[state]}"/>')
                p0 = seg_end
        y += nrows * (rh + gap) + space

    for r in rows:
        if r['funcs']:
            draw(r['name'], r['funcs'], r['funcs'][0][0], max(a + s for a, s, _ in r['funcs']), 12, 18)
    if iop:
        body.append(f'<text x="{x0}" y="{y + 8}" fill="{DIM}" font-size="12">IOP modules, '
                    f'in the order of the modrt and modlinux images</text>')
        y += 20
        for m in iop:
            if m['text']:
                draw(m['label'], m['funcs'], 0, m['text'], 10, 4)
        y += 14
    states = {state for r in rows + iop for _, _, state in r['funcs']}
    legend = [entry for entry in (('done', 'decompiled'), ('todo', 'to do'), ('asm', 'hand-written asm'))
              if entry[0] in states]
    lx = x0
    for key, text in legend:
        body.append(f'<rect x="{lx}" y="{y}" width="10" height="10" fill="{COLORS[key]}"/>')
        body.append(f'<text x="{lx + 16}" y="{y + 9}" fill="{DIM}" font-size="12">{text}</text>')
        lx += 30 + 8 * len(text)
    w, h = x0 + cols + 20, y + 24
    head = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}" '
            f'font-family="ui-monospace,monospace">', f'<rect width="{w}" height="{h}" fill="{BG}" rx="6"/>',
            f'<text x="{x0}" y="18" fill="{DIM}" font-size="12">.text, one pixel = {bpp} bytes</text>']
    return '\n'.join(head + body + ['</svg>']) + '\n'


def main():
    if not os.path.isdir('expected/asm'):
        sys.exit('error: expected/asm missing, run make split')
    rows = collect()
    sbios_row = sbios()
    ee = rows + [sbios_row] if sbios_row else rows
    iop = iop_modules() if os.path.exists(iopimg.IMAGE) else []
    table(ee, iop)
    if '--svg' in sys.argv[1:]:
        os.makedirs('docs/progress', exist_ok=True)
        open('docs/progress/bars.svg', 'w').write(svg_bars(bar_groups(rows, sbios_row, iop)))
        open('docs/progress/map.svg', 'w').write(svg_map(ee, iop))
        print('wrote docs/progress/bars.svg, docs/progress/map.svg')


if __name__ == '__main__':
    main()
