#!/usr/bin/env python3
"""The assembly source of the object of a binary piece: binobj.py <piece.bin> <object>

The piece goes into .data whole, with the labels build/splat/asset_labels.txt
gives for the object: at an offset into the piece, or at its end.
"""
import sys

LABELS = 'build/splat/asset_labels.txt'


def main():
    if len(sys.argv) != 3:
        sys.exit('usage: binobj.py <piece.bin> <object>')
    path, obj = sys.argv[1:]
    labels = []
    for line in open(LABELS):
        o, where, name = line.split()
        if o == obj:
            labels.append((where, name))
    out = ['.section .data']
    out += [f'.globl {n}\n{n} = . + {w}' for w, n in labels if w != 'end']
    out.append(f'.incbin "{path}"')
    out += [f'.globl {n}\n{n} = .' for w, n in labels if w == 'end']
    print('\n'.join(out))


if __name__ == '__main__':
    main()
