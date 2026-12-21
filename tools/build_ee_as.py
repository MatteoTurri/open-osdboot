#!/usr/bin/env python3
"""Build ee-as 2.10-ee-001003, the assembler of Sony's first EE 2.96 tool chain
(June 2001): build_ee_as.py <output>

No binary of it survives, but its parts do:
- gas, bfd and the top-level configure scripts, from the source on the Runtime
  Library 2.4.2 tool chain disc (DTL-S2324). The archived src.tar.gz is cut
  short in gcc/config, after gas and bfd;
- libopcodes.a, libbfd.a and libiberty.a, built on 2001-06-12 in the same
  build tree as that assembler, on the same disc. gas is linked against them
  as they are, so the opcode table and BFD are Sony's;
- the headers the archive lost (include/): the binutils ones of 2000-11-06,
  the date of the Cygnus tree the release is based on, with the R5900 and VU
  parts of opcode/mips.h and elf/mips.h taken from SCE's 2.9-ee-991111-01
  source (DTL-S13010). The M_* enum of opcode/mips.h is the one the
  debugging information of the June libopcodes.a records.

gas is built in Debian 2.2 (docker/ee-as) and linked statically.
"""
import hashlib
import http.client
import io
import os
import subprocess
import sys
import tarfile
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request

if not hasattr(tarfile, 'data_filter'):
    sys.exit(f'error: Python {sys.version.split()[0]} has no tarfile filters: '
             'use 3.12 or later (or 3.8.17, 3.9.17, 3.10.12, 3.11.4)')

DTL_S2324 = ('https://archive.org/download/ps2_sdks/'
             'SCE%20Tool-Libs%202.4.2%20-%20DTL-S2324_broken.zip/'
             'SCE%20Tool-Libs%202.4.2%20-%20DTL-S2324%2Ftool_chain%2F')
SRC = (DTL_S2324 + 'tool_chain-2.96-ee-001003-1.src%2Fsce%2Fee%2Fgcc%2Fsrc%2Fsrc.tar.gz',
       '4937a3ac39bddfd1b6a0eb2e85102c02ab4c4f2096975b68956a420adacf7f2f')
LIBS = DTL_S2324 + 'tool_chain-2.96-ee-001003-1%2Fsce%2Fee%2Fgcc%2Flib%2F'
LIB_FILES = [
    ('libopcodes.a', '2a6c27524b50662b9ca3a853e5a2e15ddd4e5dcbdee791b5c6f2fafcab47377f'),
    ('libbfd.a', 'e64292d20876420f5df7003061394f898c37ea73d584cbe2a8432995055d1cb5'),
    ('libiberty.a', 'dc609146f2540d77aa10d536d4012a6a007cfa7be54319b8a786cbd590d53c89'),
]
EE_991111 = ('https://archive.org/download/PS2_SDK_CD-ROM_DUMPS/DTL-S13010_2.0.iso/'
             'sce%2Fee%2Fgcc%2Fsrc%2Fsrc.tar.gz',
             'a387faa55c37115c30a45e230d1b5d330c3f2176081352c2474536dc4d0b549c')
BINUTILS = ('https://sourceware.org/git/?p=binutils-gdb.git;a=blob_plain;'
            'hb=c4dfa77f430fbd0eb5ec1d22c2b29581091ab0fe;f=')
INCLUDE_FILES = [
    ('include/ansidecl.h', '867acbd8dfc06a498fe7284bb075f6f1551d0979598e20dbf9e6621d44fd2582'),
    ('include/aout/aout64.h', '71952f307ea8b4763005c399c718a35d620540fe35e097e6bd50f7630d4c1168'),
    ('include/aout/stab.def', '67e33b60d01ba7e4b2eac58d4a798e836d879db7f83740e16b1191d80b5ad151'),
    ('include/aout/stab_gnu.h', '471a74a189bbc6f510e173fee856dbbe2c01efe9876d574c510f2a29768f3773'),
    ('include/bfdlink.h', 'd50a2a93ca2157758b2339e3802d3e406280c76108f2aa7dc47283035cba9a8f'),
    ('include/bin-bugs.h', '84dbb8f04266001e4de4d0f20243a2ad1ff162e4f6360be0529ce0dbd9371ef9'),
    ('include/coff/ecoff.h', '1dd494df454458304f8d71f9824ffd9d001fd61e7e6da1ca9fbac495684bdbd5'),
    ('include/coff/internal.h', 'a66b000a1833c61fec8bccab3b626597b325a7cfe53463ab6fde334a04ab4688'),
    ('include/coff/sym.h', 'bc386f707a5834fc09df457f50766d076626871a650e514376c3e006dae5e57a'),
    ('include/coff/symconst.h', 'bba53ba3f65e91ed8c986f301d7bc93f1923a9f6dcbb94bc8fec861972fce7b8'),
    ('include/elf/common.h', '87d08b0525c915055c1fcbbe82d9637a5830be19a48800b8d05ed87f96018304'),
    ('include/elf/dwarf2.h', 'e0b0ac52dd6e0686a97abd4a73c9b38e9b3388478ac6165fa5daef590e357d5d'),
    ('include/elf/external.h', '4e86c8902363411104a1d91c395e4b3f435bd158d323b9a32ff8759a600cc35a'),
    ('include/elf/internal.h', '61a810f775bb83628e47123cf8fcb75f721d1e28be4ef39047a8aabb09489585'),
    ('include/elf/mips.h', '7b4b219d6a3001887f9cb0a96f195510693eb447b9be6e04fe2c1001a137dd5c'),
    ('include/elf/reloc-macros.h', '3bdc3a9d5a9c6a00aed56ff21ab552501ec7185e4d732248fdc86a1a2bebd770'),
    ('include/fopen-same.h', '28dcff1988c2754595870940f0ff615ceabe4f429e26c6f7f996181ee4a1d117'),
    ('include/getopt.h', 'fbf24752ced82730dd6a0a214b8b6d115cec61a8bbab8209f37fccb731bf720f'),
    ('include/libiberty.h', 'a66ee47b869dcc405b9c302a08ab96d452f16d5ed3c0f75205c6c7ccd6eec1ec'),
    ('include/obstack.h', 'ed45d84bb4f3c8a62b4228042ca31fe0f6ffd3150ccb6a8f1000fabd2a0be351'),
    ('include/opcode/mips.h', 'edee54385dfb2f123d3062c61366d8e0e5461690eaf32c7f32b61f71edbb1bdc'),
    ('include/progress.h', '0b56e932dc111982fbd2a3c970c9a865f425814eab71d85b8f251fa2f3e0c5d2'),
]
REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IMAGE = 'osdboot-ee-as'
DL = os.path.join(REPO, 'build', 'dl')
AS_SHA256 = '94720c7905c0e31c8466d4758cbe089204daa67c3f90d276eaa9f17885ee060d'


def check(data, digest, what):
    if hashlib.sha256(data).hexdigest() != digest:
        sys.exit(f'error: {what}: sha256 mismatch')


def fetch(url, digest, name=None):
    """The file at url, checked against its sha256 and kept in build/dl/."""
    cached = os.path.join(DL, digest)
    if os.path.exists(cached):
        with open(cached, 'rb') as f:
            data = f.read()
        if hashlib.sha256(data).hexdigest() == digest:
            return data
    print(f'fetching {name or urllib.parse.unquote(url).rsplit("/", 1)[-1]}')
    for attempt in range(6):
        try:
            with urllib.request.urlopen(url, timeout=120) as r:
                data = r.read()
            break
        except (urllib.error.URLError, http.client.HTTPException, OSError) as e:
            # sourceware limits the rate of requests to its web front end
            if isinstance(e, urllib.error.HTTPError) and e.code not in (429, 503) or attempt == 5:
                raise
            time.sleep(10 * (attempt + 1))
    check(data, digest, url)
    part = f'{cached}.{os.getpid()}'
    write(part, data)
    os.replace(part, cached)
    return data


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)


def install(path, data):
    write(path, data)
    os.chmod(path, 0o755)


def extract_cut(data, dest, keep):
    """Extract the top-level files and the directories in keep from the cut
    src.tar.gz, whose members come in name order up to gcc/."""
    with tarfile.open(fileobj=io.BytesIO(data), mode='r|gz') as tar:
        for m in tar:
            top = m.name.split('/')[1:2]
            if top == ['gcc']:
                break
            if (m.name.count('/') == 1 and m.isfile()) or (top and top[0] in keep):
                tar.extract(m, dest, filter='data')
    for d in keep:
        if not os.path.isdir(os.path.join(dest, 'src', d)):
            sys.exit(f'error: src.tar.gz: no src/{d}')


def ee_991111(*paths):
    """Files of SCE's 2.9-ee-991111-01 source."""
    data = fetch(*EE_991111, '2.9-ee-991111-01 src.tar.gz')
    with tarfile.open(fileobj=io.BytesIO(data)) as tar:
        return [tar.extractfile('src/' + p).read() for p in paths]


def workdir(prefix):
    # Under the repository, which is what Docker is sure to be able to mount.
    os.makedirs(os.path.join(REPO, 'build'), exist_ok=True)
    return tempfile.TemporaryDirectory(prefix=prefix, dir=os.path.join(REPO, 'build'))


def prepare(tmp, keep, includes):
    """Put the June libraries in tmp/libs, and in tmp/src the directories keep
    of the June source with the binutils headers includes; return tmp/src."""
    for name, digest in LIB_FILES:
        write(os.path.join(tmp, 'libs', name), fetch(LIBS + name, digest))
    extract_cut(fetch(*SRC, '2.96-ee-001003 src.tar.gz'), tmp, keep)
    src = os.path.join(tmp, 'src')
    for path, digest in includes:
        write(os.path.join(src, path), fetch(BINUTILS + path, digest, path))
    return src


def build_in_image(tmp, tool, outputs):
    """Run docker/ee-as/build.sh tool on tmp/src and tmp/libs; return the
    files of outputs, {name: sha256}, it makes."""
    docker = os.path.join(REPO, 'docker', 'ee-as')
    subprocess.run(['docker', 'build', '-q', '--platform', 'linux/386', '-t', IMAGE, docker],
                   check=True, stdout=subprocess.DEVNULL)
    out = os.path.join(tmp, 'out')
    os.makedirs(out)
    try:
        subprocess.run(['docker', 'run', '--rm', '--platform', 'linux/386', '--network', 'none',
                        '--user', f'{os.getuid()}:{os.getgid()}',
                        '-v', f'{tmp}/src:/src:ro', '-v', f'{tmp}/libs:/libs:ro', '-v', f'{out}:/out',
                        '-v', f'{os.path.join(docker, "build.sh")}:/build.sh:ro',
                        IMAGE, 'sh', '/build.sh', tool], check=True)
    except subprocess.CalledProcessError:
        log = os.path.join(out, f'ee-{tool}.log')
        if os.path.exists(log):
            sys.stderr.writelines(open(log, errors='replace').readlines()[-40:])
        sys.exit(f'error: building ee-{tool} failed')
    files = []
    for name, digest in outputs.items():
        with open(os.path.join(out, name), 'rb') as f:
            files.append(f.read())
        check(files[-1], digest, f'the rebuilt {name}')
    return files


def between(s, a, b):
    i = s.index(a)
    return s[i:s.index(b, i)]


def replace(s, old, new):
    if old not in s:
        sys.exit(f'error: source merge: {old!r} not found')
    return s.replace(old, new, 1)


def opcode_mips_h(m, ee):
    """binutils' opcode/mips.h with the R5900 and VR5400 parts of SCE's."""
    m = replace(m, '#define OP_MASK_CODE20\t\t0xfffff\n', '#define OP_MASK_CODE20\t\t0xfffff\n'
                + between(ee, '#define OP_MASK_VECBYTE', '\n/* This structure holds').rstrip('\n') + '\n')
    m = replace(m, '   "H" 3 bit sel field (OP_*_SEL)\n', '   "H" 3 bit sel field (OP_*_SEL)\n'
                + between(ee, '   "e" 5 bit vector register byte', '\n   Macro instructions:') + '\n')
    m = replace(m, '   ","  separates operands\n',
                '   ","  separates operands\n'
                '   "[]" brackets around index for vector-op scalar operand specifier (vr5400)\n'
                '   "+-" auto inc/dec decorators\n')
    # The values of the June table's membership fields: the R5900 bit and
    # INSN_GP32 differ from those of 2.9-ee-991111.
    m = replace(m, '#define INSN_GP32                   0x00001000\n',
                '#define INSN_GP32                   0x00002000\n'
                '/* NEC VR5400 instruction.  */\n#define INSN_5400\t\t    0x00004000\n'
                '/* Toshiba R5900 instruction */\n#define INSN_5900                   0x00000200\n')
    m = replace(m, '#define CPU_R5000\t5000\n',
                '#define CPU_R5000\t5000\n#define CPU_VR5400\t5400\n#define CPU_R5900\t5900\n')
    m = replace(m, '     || (cpu == CPU_R3900  && ((insn)->membership & INSN_3900) != 0))\n',
                '     || (cpu == CPU_R3900  && ((insn)->membership & INSN_3900) != 0)\t\\\n'
                '     || (cpu == CPU_R5900  && ((insn)->membership & INSN_5900) != 0)\t\\\n'
                '     || (cpu == CPU_VR5400 && ((insn)->membership & INSN_5400) != 0))\n')
    m = replace(m, '    M_LL_AB,\n    M_LLD_AB,\n', '    M_LL_AB,\n    M_LLD_AB,\n    M_LQ_AB,\n')
    return replace(m, '    M_SH_AB,\n', '    M_SH_AB,\n    M_SQ_AB,\n')


def elf_mips_h(m, ee):
    """binutils' elf/mips.h with the DVP relocations, sections and symbols of SCE's."""
    m = replace(m, '  RELOC_NUMBER (R_MIPS16_GPREL, 101)\n', '  RELOC_NUMBER (R_MIPS16_GPREL, 101)\n'
                + between(ee, '  /* This is used by a mips co-processor instruction.  */',
                          '  /* These are GNU extensions to enable C++'))
    m = replace(m, '#define E_MIPS_MACH_MIPS32\t0x00890000\n',
                '#define E_MIPS_MACH_MIPS32\t0x00890000\n#define E_MIPS_MACH_5400\t0x00910000\n'
                '#define E_MIPS_MACH_5900\t0x00920000\n#define E_MIPS_MACH_5000\t0x00930000\n')
    m = replace(m, '#define SHT_MIPS_PDR_EXCEPTION\t0x70000029\n', '#define SHT_MIPS_PDR_EXCEPTION\t0x70000029\n\n'
                + between(ee, '/* The VU overlay table.  */', '\n\n/* A section of type SHT_MIPS_LIBLIST'))
    m = replace(m, '#define STO_PROTECTED\t\tSTV_PROTECTED\n', '#define STO_PROTECTED\t\tSTV_PROTECTED\n\n'
                + between(ee, '/* These values are used for the dvp.  */', '\n\n/* This value is used for a mips16'))
    i = m.rindex('#endif /* _ELF_MIPS_H */')
    return m[:i] + between(ee, '/* The vu overlay table is an array of this.  */', '#endif /* _ELF_MIPS_H */') + m[i:]


def build():
    """The assembler, as bytes."""
    with workdir('ee-as.') as tmp:
        src = prepare(tmp, {'gas', 'bfd', 'config'}, INCLUDE_FILES)
        headers = ('include/opcode/mips.h', 'include/elf/mips.h')
        for h, ee, merge in zip(headers, ee_991111(*headers), (opcode_mips_h, elf_mips_h)):
            p = os.path.join(src, h)
            text = merge(open(p, encoding='latin-1').read(), ee.decode('latin-1'))
            write(p, text.encode('latin-1'))
        return build_in_image(tmp, 'as', {'ee-as': AS_SHA256})[0]


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('usage: build_ee_as.py <output>')
    install(sys.argv[1], build())
