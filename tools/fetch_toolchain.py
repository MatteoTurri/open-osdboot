#!/usr/bin/env python3
"""Put the Sony compilers in docker/toolchain/<name>/.

The EE and IOP compilers come from the "compilers" release of
github.com/decompme/compilers (i386 Linux builds): ee-gcc2.96-001003-1, the
January 2002 EE gcc 2.96 with its assembler, and iop-gcc2.8.1. They run
inside the osdboot-env image, which has the i386 runtime.

The SBIOS comes from the PS2 Linux Kit's tool chain, gcc 2.95.2 and binutils
2.9EE for mipsEEel-linux (its assembler and its linker), rebuilt from the Kit's
sources in docker/kit into kit-gcc2.95.2; what the build gives is checked
against KIT.

Downloads are checked against their sha256 and kept in build/dl/.
"""
import hashlib
import io
import os
import shutil
import subprocess
import sys
import tarfile
import urllib.request

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEST = os.path.join(REPO, 'docker', 'toolchain')
DL = os.path.join(REPO, 'build', 'dl')
URL = 'https://github.com/decompme/compilers/releases/download/compilers/'

# name: decomp.me archive, sha256
COMPILERS = {
    'ee-gcc2.96-001003-1': ('ee-gcc2.96.tar.xz', '0590d2ca9da8f5903889d66761220d14b47a8d14ba987ca53db84a1650a1fd0a'),
    'iop-gcc2.8.1': ('iop-gcc2.8.1.tar.gz', '1f602e146f5be218cb3c84cda615432035bcf4a4f1a5f249164163a456ac929a'),
}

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


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def check(data, digest, what):
    if sha256(data) != digest:
        sys.exit(f'error: {what}: sha256 mismatch')


def fetch(url, digest):
    """The file at url, checked against its sha256 and kept in build/dl/."""
    cached = os.path.join(DL, digest)
    if os.path.exists(cached):
        with open(cached, 'rb') as f:
            data = f.read()
        if sha256(data) == digest:
            return data
    print(f'fetching {url.rsplit("/", 1)[-1]}')
    with urllib.request.urlopen(url, timeout=120) as r:
        data = r.read()
    check(data, digest, url)
    os.makedirs(DL, exist_ok=True)
    part = f'{cached}.{os.getpid()}'
    with open(part, 'wb') as f:
        f.write(data)
    os.replace(part, cached)
    return data


def fetch_compiler(name, archive, digest):
    dest = os.path.join(DEST, name)
    if os.path.isdir(dest):
        return
    tmp = dest + '.tmp'
    shutil.rmtree(tmp, ignore_errors=True)
    os.makedirs(tmp)
    with tarfile.open(fileobj=io.BytesIO(fetch(URL + archive, digest))) as tar:
        tar.extractall(tmp, filter='data')
    os.rename(tmp, dest)


def file_sha256(path):
    try:
        with open(path, 'rb') as f:
            return sha256(f.read())
    except FileNotFoundError:
        return None


def build_kit():
    name, files = KIT
    dest = os.path.join(DEST, name)
    if all(file_sha256(os.path.join(dest, p)) == d for p, d in files.items()):
        return
    print(f'building {name}')
    tmp = dest + '.tmp'
    shutil.rmtree(tmp, ignore_errors=True)
    subprocess.run(['docker', 'build', '-q', '--platform', 'linux/amd64', f'--output={tmp}',
                    os.path.join(REPO, 'docker', 'kit')], check=True)
    for p, d in files.items():
        with open(os.path.join(tmp, p), 'rb') as f:
            check(f.read(), d, f'{name}/{p}')
    shutil.rmtree(dest, ignore_errors=True)
    os.rename(tmp, dest)


def main():
    for name, (archive, digest) in COMPILERS.items():
        fetch_compiler(name, archive, digest)
    build_kit()
    print(f'toolchain ready in {os.path.relpath(DEST)}/')


if __name__ == '__main__':
    main()
