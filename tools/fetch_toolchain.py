#!/usr/bin/env python3
"""Put the Sony compilers in docker/toolchain/<name>/.

Source: the "compilers" release of github.com/decompme/compilers (i386 Linux
builds). They run inside the osdboot-env image, which has the i386 runtime.

osdboot was built with the first EE 2.96 release, "2.96-ee-001003" of June
2001; decomp.me has the January 2002 one, 2.96-ee-001003-1. The June cc1 and
cpp0 survive on the Runtime Library 2.4.2 tool chain disc (DTL-S2324, archived
on archive.org); its assembler (tools/build_ee_as.py), linker and strip
(tools/build_ee_ld.py) are rebuilt from the same disc. ee-gcc2.96-001003 is the
2002 package, whose driver it keeps, with the June cc1, cpp0 and assembler in
place of its own, and the June linker and strip, which it lacks, for
OSDBOOT.ELF. The disc's crtbegin.o and crtend.o, which the 2002 package lacks,
give the constructor and destructor lists both programs are linked with.

The SBIOS comes from the PS2 Linux Kit's tool chain, gcc 2.95.2 and binutils
2.9EE for mipsEEel-linux (its assembler and its linker), rebuilt from the Kit's
sources in docker/kit into kit-gcc2.95.2; what the build gives is checked
against KIT.
"""
import functools
import hashlib
import io
import os
import shutil
import subprocess
import tarfile

import build_ee_as
import build_ee_ld
from build_ee_as import check, fetch, install

URL = 'https://github.com/decompme/compilers/releases/download/compilers/'
GCC_LIB = build_ee_as.LIBS + 'gcc-lib%2Fee%2F2.96-ee-001003%2F'
DEST = os.path.join(build_ee_as.REPO, 'docker', 'toolchain')
# one build makes both ee-ld and ee-strip
build_ld = functools.cache(build_ee_ld.build)

# decomp.me's archives
ARCHIVES = {
    'ee-gcc2.96.tar.xz': '0590d2ca9da8f5903889d66761220d14b47a8d14ba987ca53db84a1650a1fd0a',
    'ee-gcc2.9-991111.tar.xz': '99cb5db603cd985b50fc6851157020ad69489f2227309ccf825bd43ac7bc19dd',
    'iop-gcc2.8.1.tar.gz': '1f602e146f5be218cb3c84cda615432035bcf4a4f1a5f249164163a456ac929a',
}
# name, archive, files replaced in it: (paths, url or a function that builds it, sha256)
EE_AS = ('ee/bin/as', 'bin/ee-as')
EE_LD = ('ee/bin/ld', 'bin/ee-ld')
EE_STRIP = ('ee/bin/strip', 'bin/ee-strip')
COMPILERS = [
    # osdboot itself, zlib, libc, libgcc, libgraph, libcdvd, the launcher
    ('ee-gcc2.96-001003', 'ee-gcc2.96.tar.xz', [
         (('lib/gcc-lib/ee/2.96-ee-001003-1/cc1',), GCC_LIB + 'cc1',
          '8d3c3452c64c06d592c6f988e8575da153c346c1a4e889a063cb9c96db55c6c8'),
         (('lib/gcc-lib/ee/2.96-ee-001003-1/cpp0',), GCC_LIB + 'cpp0',
          'ceca222329e6ebf32401898d9ed003bcbb060a6f531ab5678fc119bfa3d2ae68'),
         (EE_AS, build_ee_as.build, build_ee_as.AS_SHA256),
         (EE_LD, lambda: build_ld()[0], build_ee_ld.LD_SHA256),
         (EE_STRIP, lambda: build_ld()[1], build_ee_ld.STRIP_SHA256),
         (('lib/gcc-lib/ee/2.96-ee-001003-1/crtbegin.o',), GCC_LIB + 'crtbegin.o',
          '591816a5e028981a759ab1a3e16912631721a3a4e9ae6993b6e5b28386978f8b'),
         (('lib/gcc-lib/ee/2.96-ee-001003-1/crtend.o',), GCC_LIB + 'crtend.o',
          '8f403dc34de8d43a2c4fb1233d300d7f2412e04470159f2bf148dae4f9648ff5'),
     ]),
    # its assembler assembles the versioned SCE libraries (2300 to 2340)
    ('ee-gcc2.96-001003-1', 'ee-gcc2.96.tar.xz', []),
    # libkernl, libpad, libdma, libmc, libscf, libusbkb, the LoadExecPS2
    # replacements of the launcher
    ('ee-gcc2.9-991111', 'ee-gcc2.9-991111.tar.xz', []),
    # the IOP modules
    ('iop-gcc2.8.1', 'iop-gcc2.8.1.tar.gz', []),
]

# the SBIOS: the Kit's driver, cpp, cc1, assembler and linker, as docker/kit builds them
KIT = ('kit-gcc2.95.2', {
    'bin/gcc': '69175f2b11e9eff897eb3a32589d7069081573d8c008a3fe2f234852599c3172',
    'bin/ld': '511ff36bff22360cd7775569eb7281f6ab5f4f8714a20a0092030dbd43f440ab',
    'lib/gcc-lib/mipsEEel-linux/2.95.2/cpp':
        '976864341074cd443f84f0b8d74b37e6860feef4a73b1f430d18cac6b2a0b8a5',
    'lib/gcc-lib/mipsEEel-linux/2.95.2/cc1':
        'db14859075deb4ad683689b0f02040af6544f2890e1c89759b1f9a0f42069fa8',
    'lib/gcc-lib/mipsEEel-linux/2.95.2/as':
        '03c7cfa969b35e11680a880de6c31eb3ff9cb738d95000ed5875e6532f247bb3',
})


def sha256(path):
    try:
        with open(path, 'rb') as f:
            return hashlib.sha256(f.read()).hexdigest()
    except FileNotFoundError:
        return None


def replace_files(root, overlay):
    """Put the replaced files in place, those already there excepted."""
    for paths, url, digest in overlay:
        if all(sha256(os.path.join(root, p)) == digest for p in paths):
            continue
        if callable(url):
            print(f'building {paths[0]}')
            data = url()
        else:
            data = fetch(url, digest)
        for p in paths:
            install(os.path.join(root, p), data)


def build_kit():
    name, files = KIT
    dest = os.path.join(DEST, name)
    if all(sha256(os.path.join(dest, p)) == d for p, d in files.items()):
        return
    print(f'building {name}')
    tmp = dest + '.tmp'
    shutil.rmtree(tmp, ignore_errors=True)
    subprocess.run(['docker', 'build', '-q', '--platform', 'linux/amd64', f'--output={tmp}',
                    os.path.join(build_ee_as.REPO, 'docker', 'kit')], check=True)
    for p, d in files.items():
        with open(os.path.join(tmp, p), 'rb') as f:
            check(f.read(), d, f'{name}/{p}')
    shutil.rmtree(dest, ignore_errors=True)
    os.rename(tmp, dest)


def main():
    for name, archive, overlay in COMPILERS:
        dest = os.path.join(DEST, name)
        if not os.path.isdir(dest):
            tmp = dest + '.tmp'
            shutil.rmtree(tmp, ignore_errors=True)
            os.makedirs(tmp)
            with tarfile.open(fileobj=io.BytesIO(fetch(URL + archive, ARCHIVES[archive]))) as tar:
                tar.extractall(tmp, filter='data')
            replace_files(tmp, overlay)
            os.rename(tmp, dest)
        else:
            replace_files(dest, overlay)
    build_kit()
    print(f'toolchain ready in {os.path.relpath(DEST)}/')


if __name__ == '__main__':
    main()
