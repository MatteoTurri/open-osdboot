#!/usr/bin/env python3
"""Run splat on every target (config/*.yaml, see TARGETS).

Two passes per target:
  expected/   the reference disassembly: the whole program as asm, the C
              objects and the assembly sources included (the universe of
              tools/progress.py)
  asm/        the working split: the .bss kept as assembly, the binary pieces
              (assets/), and the linker scripts that put them together with
              the objects of src/

The assembly sources are in src/ (hasm subsegments, with hasm_in_src_path,
hasm_cpp ones for the .S files that go through the preprocessor and hasm_data
ones for the sources that hold only .data, types of tools/splat_ext): splat
writes a hasm or hasm_cpp file where it is missing and never a hasm_data one,
so each must be there before it runs.

splat gives the symbols it cannot place in a source a fixed address
(undefined_syms_auto). For osdboot, which embeds pieces built here that may
change size (the launcher, the IOP reset images, the SBIOS, srcfile and
lbbyee_stub), the symbols inside the program follow the pieces that hold them
instead: those in a binary piece become labels of its
object (build/splat/asset_labels.txt, read by tools/binobj.py), _end the end
of .bss, and the others are left to the objects that define them.
"""
import copy
import os
import shutil
import subprocess
import sys
import tempfile

import yaml

TARGETS = ['config/osdboot.yaml', 'config/launcher.yaml']
RELINKED = 'config/osdboot.yaml'        # the target whose symbols follow the layout
LABELS = 'build/splat/asset_labels.txt'
# The subsegment types built from a source, and the suffix of the assembly sources.
SOURCES = ('c', 'cpp', 'hasm', 'hasm_cpp', 'hasm_data')
ASM_SUFFIX = {'hasm': '.s', 'hasm_cpp': '.S', 'hasm_data': '.s'}
ROOT = os.getcwd()
LOADER = getattr(yaml, 'CSafeLoader', yaml.SafeLoader)


def load(path):
    """A splat config."""
    with open(path) as f:
        return yaml.load(f, Loader=LOADER)


def as_reference(cfg):
    ref = copy.deepcopy(cfg)
    o = ref['options']
    name = o['basename']
    o['base_path'] = ROOT
    o['asm_path'] = os.path.join('expected', o['asm_path'])
    o['asset_path'] = os.path.join('build/expected', o['asset_path'])
    o['ld_script_path'] = f'build/expected/{name}.ld'
    o['undefined_funcs_auto_path'] = f'build/expected/{name}_undefined_funcs_auto.txt'
    o['undefined_syms_auto_path'] = f'build/expected/{name}_undefined_syms_auto.txt'
    o['cache_path'] = f'build/expected/{name}_cache'
    for seg in ref['segments']:
        for sub in seg.get('subsegments', []) if isinstance(seg, dict) else []:
            if isinstance(sub, list) and len(sub) > 1 and sub[1] in SOURCES:
                sub[1] = 'data' if sub[1] == 'hasm_data' else 'asm'
            elif isinstance(sub, dict) and sub.get('type') in SOURCES:
                sub['type'] = 'data' if sub['type'] == 'hasm_data' else 'asm'
    return ref


def splat(paths):
    """Run splat on each config, side by side (their outputs do not overlap)."""
    runs = []
    for path in paths:
        log = tempfile.TemporaryFile('w+')
        runs.append((path, log, subprocess.Popen([sys.executable, '-m', 'splat', 'split', path],
                                                 stdout=log, stderr=subprocess.STDOUT, text=True)))
    failed = []
    for path, log, proc in runs:
        if proc.wait():
            log.seek(0)
            sys.stderr.write(log.read())
            failed.append(path)
        log.close()
    if failed:
        sys.exit(f'error: splat failed on {", ".join(failed)}')


def subsegments(cfg):
    """The program's segment, the (start, type, name, next start) of its subsegments, file
    offsets (name '' where none is given), and the end of the program."""
    seg, end = cfg['segments']              # the program, then the bare end of the file
    subs = [(s[0], s[1], s[2] if len(s) > 2 else '') if isinstance(s, list)
            else (s['start'], s['type'], s.get('name', '')) for s in seg['subsegments']]
    nexts = [s[0] for s in subs[1:]] + [end[0]]
    return seg, [(*s, nxt) for s, nxt in zip(subs, nexts)], end[0]


def check_sources(cfg):
    """Every assembly source the config names must exist, or splat writes one."""
    src = cfg['options']['src_path']
    paths = [f'{src}/{name}{ASM_SUFFIX[typ]}' for _, typ, name, _ in subsegments(cfg)[1] if typ in ASM_SUFFIX]
    missing = [p for p in paths if not os.path.exists(p)]
    if missing:
        sys.exit('error: missing assembly sources: ' + ' '.join(missing))


def relink(cfg):
    """Move the fixed symbols inside the program into its pieces (see above)."""
    o = cfg['options']
    seg, subs, end = subsegments(cfg)
    vram = seg['vram']
    bss_end = vram + end + seg['bss_size']
    assets = []                                 # (vram start, vram end, object)
    for start, typ, name, nxt in subs:
        if typ == 'bin':
            assets.append((vram + start, vram + nxt, f'build/{o["asset_path"]}/{name}.bin.o'))
    keep, labels = [], []
    for line in open(o['undefined_syms_auto_path']):
        name, value = line.split(' = ')
        addr = int(value.rstrip(';\n'), 16)
        if not vram <= addr <= bss_end:
            keep.append(line)
        elif addr == bss_end:
            keep.append(f'{name} = {seg["name"]}_BSS_END;\n')
        else:
            inside = [(start, obj) for start, stop, obj in assets if start <= addr < stop]
            ends = [obj for start, stop, obj in assets if addr == stop]
            if inside:
                labels.append(f'{inside[0][1]} {addr - inside[0][0]:#x} {name}\n')
            elif ends:
                labels.append(f'{ends[0]} end {name}\n')
    open(o['undefined_syms_auto_path'], 'w').writelines(keep)
    open(LABELS, 'w').writelines(labels)


def main():
    # splat never removes what it wrote before: start from empty output trees so
    # functions that moved to C leave no stale .s behind
    for d in ('asm', 'expected/asm'):
        shutil.rmtree(d, ignore_errors=True)
    os.makedirs('build/expected', exist_ok=True)
    cfgs, paths = {}, []
    for target in TARGETS:
        cfg = cfgs[target] = load(target)
        check_sources(cfg)
        ref = f'build/expected/{os.path.basename(target)}'
        with open(ref, 'w') as f:
            yaml.safe_dump(as_reference(cfg), f, sort_keys=False)
        paths += [ref, target]
    splat(paths)
    relink(cfgs[RELINKED])
    for target in TARGETS:
        print(f'split {target}')

if __name__ == '__main__':
    main()
