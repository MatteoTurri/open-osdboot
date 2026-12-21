#!/usr/bin/env python3
"""XXTEA (Corrected Block TEA, Wheeler and Needham), as the wrapper of OSDBOOT.ELF
uses it: xxtea.py <in.bin> <key.bin> <out.bin> encrypts in.bin, little-endian
32-bit words, with the 16 bytes of key.bin, the key of the wrapper's source
(the .data of its main.c object).

tools/extract.py decrypts with the same routines.
"""
import struct
import sys

DELTA = 0x9e3779b9
MASK = 0xffffffff


def _mx(z, y, total, key, p, e):
    return ((((z >> 5) ^ (y << 2)) + ((y >> 3) ^ (z << 4))) ^ ((total ^ y) + (key[(p & 3) ^ e] ^ z))) & MASK


def _words(data):
    if len(data) % 4 or len(data) < 8:
        raise ValueError('XXTEA works on two or more 32-bit words')
    return list(struct.unpack(f'<{len(data) // 4}I', data))


def encrypt(data, key):
    v, k = _words(data), struct.unpack('<4I', key)
    n = len(v)
    z, total = v[n - 1], 0
    for _ in range(6 + 52 // n):
        total = (total + DELTA) & MASK
        e = (total >> 2) & 3
        for p in range(n):
            y = v[(p + 1) % n]
            v[p] = (v[p] + _mx(z, y, total, k, p, e)) & MASK
            z = v[p]
    return struct.pack(f'<{n}I', *v)


def decrypt(data, key):
    v, k = _words(data), struct.unpack('<4I', key)
    n = len(v)
    total = ((6 + 52 // n) * DELTA) & MASK
    y = v[0]
    while total:
        e = (total >> 2) & 3
        for p in range(n - 1, -1, -1):
            z = v[p - 1]
            v[p] = (v[p] - _mx(z, y, total, k, p, e)) & MASK
            y = v[p]
        total = (total - DELTA) & MASK
    return struct.pack(f'<{n}I', *v)


def main():
    if len(sys.argv) != 4:
        sys.exit('usage: xxtea.py <in.bin> <key.bin> <out.bin>')
    src, key, out = sys.argv[1:]
    key = open(key, 'rb').read()
    if len(key) != 16:
        sys.exit(f'error: {sys.argv[2]}: a key is 16 bytes, not {len(key)}')
    open(out, 'wb').write(encrypt(open(src, 'rb').read(), key))


if __name__ == '__main__':
    main()
