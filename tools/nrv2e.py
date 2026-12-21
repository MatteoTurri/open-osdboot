"""UCL NRV2E decompressor, 8-bit bit buffer (the variant used by the osdboot unpacker stub)."""


def decompress(src, out_len):
    dst = bytearray()
    bb = 0
    pos = 0
    last_off = 1

    def bit():
        nonlocal bb, pos
        if bb & 0x7f:
            bb = (bb << 1) & 0x1ff
        else:
            bb = src[pos] * 2 + 1
            pos += 1
        return bb >> 8

    while True:
        while bit():
            dst.append(src[pos])
            pos += 1
        off = 1
        while True:
            off = off * 2 + bit()
            if bit():
                break
            off = (off - 1) * 2 + bit()
        if off == 2:
            off = last_off
            mlen = bit()
        else:
            off = ((off - 3) * 256 + src[pos]) & 0xffffffff
            pos += 1
            if off == 0xffffffff:
                break
            mlen = (off ^ 0xffffffff) & 1
            off = (off >> 1) + 1
            last_off = off
        if mlen:
            mlen = 1 + bit()
        elif bit():
            mlen = 3 + bit()
        else:
            mlen += 1
            while True:
                mlen = mlen * 2 + bit()
                if bit():
                    break
            mlen += 3
        mlen += off > 0x500
        start = len(dst) - off
        for i in range(mlen + 1):
            dst.append(dst[start + i])
    if len(dst) != out_len:
        raise ValueError(f'decompressed {len(dst):#x} bytes, expected {out_len:#x}')
    return bytes(dst), pos
