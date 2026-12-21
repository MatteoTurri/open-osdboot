#!/usr/bin/env python3
"""Compile one C file, or assemble one assembly source, with the tool chain
config/compilers.txt assigns to it: cc.py <src> <obj>

A C file also gets <obj>.d, the headers it includes, for make.

cc.py --flags writes build/<src>.flags for every source under src/: the line
config/compilers.txt gives it, the file written again only where that line
changed, so that make rebuilds the objects of the lines that changed."""
import fnmatch
import glob
import os
import struct
import subprocess
import sys

import elf

TOOLCHAIN = os.path.abspath('docker/toolchain')
CONFIG = 'config/compilers.txt'

# The assemblers of the Sony tool chains (gas 2.9.1 and the 2.9-ee one) relax the
# macro of a load from a symbol by moving its long form over the short one with
# memcpy, source and destination overlapping (md_convert_frag). The SSSE3 memcpy
# the i386 glibc of the image picks copies such a block wrongly when the heap
# puts it at some alignments, which vary with the length of the output file name:
# the `lui` of the symbol's high half comes out as the load that follows it. With
# these features off glibc uses its plain forward copy, which those programs
# were written against, whatever the processor.
GLIBC_TUNABLES = 'glibc.cpu.hwcaps=-SSSE3,-Fast_Unaligned_Load'


def rules():
    """The lines of config/compilers.txt: [pattern, tool chain, flag...]."""
    with open(CONFIG) as f:
        return [fields for fields in (line.split('#', 1)[0].split() for line in f) if fields]


def lookup(src, table=None):
    """The tool chain and flags of the first line whose pattern matches src, {stem} in the
    flags being the name of src without its directory and extension."""
    stem = os.path.splitext(os.path.basename(src))[0]
    for pattern, name, *flags in table or rules():
        if fnmatch.fnmatch(src, pattern):
            return name, [f.replace('{stem}', stem) for f in flags]
    sys.exit(f'error: no compiler for {src} in {CONFIG}')


def write_flags():
    table = rules()
    for top, dirs, files in os.walk('src'):
        for f in files:
            if not f.endswith(('.c', '.s', '.S')):
                continue
            src = os.path.join(top, f)
            name, flags = lookup(src, table)
            line = ' '.join([name] + flags) + '\n'
            path = f'build/{src}.flags'
            if not os.path.exists(path) or open(path).read() != line:
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path, 'w') as out:
                    out.write(line)


def fix_symtab(obj):
    """The Sony assemblers write a .symtab sh_info (index of the first global) that
    stops short of their last local labels, and leave static symbols defined after
    a global (static functions, file-scope statics) among the globals; modern ld
    rejects both. Move the locals first, renumber the relocations, recount sh_info."""
    d = bytearray(open(obj, 'rb').read())
    e = elf.Elf(d)
    shoff, = struct.unpack_from('<I', d, 0x20)
    changed = False
    for i, sh in enumerate(e.sh):
        if sh.type != elf.SHT_SYMTAB:
            continue
        syms = [bytes(d[k:k + sh.entsize]) for k in range(sh.offset, sh.offset + sh.size, sh.entsize)]
        local = [s[12] >> 4 == elf.STB_LOCAL for s in syms]          # st_info: binding << 4 | type
        order = sorted(range(len(syms)), key=lambda n: not local[n])
        first = sum(local)
        if order != list(range(len(syms))):
            new_index = {old: new for new, old in enumerate(order)}
            for n, old in enumerate(order):
                d[sh.offset + n * sh.entsize:sh.offset + (n + 1) * sh.entsize] = syms[old]
            for rel in e.sh:
                if rel.type not in (elf.SHT_RELA, elf.SHT_REL) or rel.link != i:
                    continue
                for k in range(rel.offset, rel.offset + rel.size, rel.entsize):
                    r_info, = struct.unpack_from('<I', d, k + 4)
                    r_info = new_index[r_info >> 8] << 8 | (r_info & 0xff)
                    struct.pack_into('<I', d, k + 4, r_info)
            changed = True
        if first != sh.info:
            struct.pack_into('<I', d, shoff + elf.SHDR_SIZE * i + 28, first)     # sh_info
            changed = True
    if changed:
        open(obj, 'wb').write(d)


def main():
    if sys.argv[1:] == ['--flags']:
        write_flags()
        return
    os.environ['GLIBC_TUNABLES'] = GLIBC_TUNABLES
    if len(sys.argv) != 3:
        sys.exit('usage: cc.py <src.c|src.s|src.S> <obj.o>\n       cc.py --flags')
    src, obj = sys.argv[1:3]
    name, flags = lookup(src)
    os.makedirs(os.path.dirname(obj), exist_ok=True)
    if src.endswith(('.s', '.S')):    # an assembly source; the driver preprocesses a .S
        run(driver(name) + flags + ['-c', src, '-o', obj])
        fix_symtab(obj)
        return
    # "cc+as": compile with the first toolchain, assemble with the second
    name, _, as_name = name.partition('+')
    gcc = driver(name)
    if name.startswith('iop-'):
        incs = ('include/iop', 'include/common')
    elif name.startswith('kit-'):
        incs = ('src/sbios', 'include/common')
    else:
        incs = ('include', 'include/sce', 'include/common', 'src', 'src/sunrpc')
    common = flags + ['-I' + os.path.abspath(d) for d in incs] + ['-Wp,-MD,' + os.path.abspath(obj) + '.d']
    # The SCE libraries were built in the directory of each library: their
    # __FILE__ is the bare file name (the assertions of libscf.c).
    cwd = os.path.dirname(src) if src.startswith('src/sce/') else None
    source = os.path.relpath(src, cwd or '.')
    if as_name:
        asm = obj[:-2] + '.s'
        run(gcc + common + ['-S', source, '-o', os.path.abspath(asm)], cwd)
        run(driver(as_name) + flags + ['-c', asm, '-o', obj])
    else:
        run(gcc + common + ['-c', source, '-o', os.path.abspath(obj)], cwd)
    write_deps(obj, cwd)
    fix_symtab(obj)


def run(cmd, cwd=None):
    if subprocess.run(cmd, cwd=cwd).returncode:
        sys.exit(1)


def write_deps(obj, cwd):
    """Write the dependencies the preprocessor gave (<obj>.d) again for make: obj depends on its
    source and headers, named from the top of the tree (the preprocessor names the target after
    the source, and a header from where it ran), and each header is a target of its own without
    prerequisites, so that removing one does not stop the build."""
    dep = obj + '.d'
    with open(dep) as f:
        paths = f.read().replace('\\\n', ' ').split(':', 1)[1].split()
    files = list(dict.fromkeys(os.path.relpath(os.path.join(cwd or '.', p)) for p in paths))
    with open(dep, 'w') as f:
        f.write(f'{obj}: {" ".join(files)}\n')
        f.writelines(f'{h}:\n' for h in files[1:])


def driver(name):
    """The gcc driver of a toolchain, with the -B options that find its own tools."""
    root = os.path.join(TOOLCHAIN, name)
    if not os.path.isdir(root):
        sys.exit(f'error: {os.path.relpath(root)} missing: run make setup')
    if name.startswith('iop-'):
        dirs = glob.glob(f'{root}/lib/gcc-lib/mipsel-scei-elfl/*/')
        return [f'{root}/bin/iop-gcc'] + [f'-B{d}' for d in dirs]
    if name.startswith('kit-'):
        return [f'{root}/bin/gcc', f'-B{root}/lib/gcc-lib/mipsEEel-linux/2.95.2/']
    dirs = [f'{root}/ee/bin/'] + glob.glob(f'{root}/lib/gcc-lib/ee/*/')
    return [f'{root}/bin/ee-gcc'] + [f'-B{d}' for d in dirs]


if __name__ == '__main__':
    main()
