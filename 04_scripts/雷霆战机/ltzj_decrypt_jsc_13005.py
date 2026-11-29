#!/usr/bin/env python3
# 雷霆战机 1.30.5 · 主 jsc XXTEA 解密（密钥见 10_docs/雷霆战机/官方jsc_XXTEA解密_20260816.md）
import sys, struct

DELTA = 0x9E3779B9
MASK = 0xFFFFFFFF

def to_u32(b):
    n = len(b) // 4
    return list(struct.unpack("<%dI" % n, b[:n*4]))

def to_bytes(v):
    return struct.pack("<%dI" % len(v), *v)

def xxtea_decrypt(data, key):
    v = to_u32(data)
    k = to_u32(key)
    n = len(v)
    if n < 2:
        return data
    rounds = 6 + 52 // n
    total = (rounds * DELTA) & MASK
    y = v[0]
    while total:
        e = (total >> 2) & 3
        for p in range(n - 1, 0, -1):
            z = v[p - 1]
            mx = (((z >> 5) ^ (y << 2)) + ((y >> 3) ^ (z << 4))) ^ ((total ^ y) + (k[(p & 3) ^ e] ^ z))
            v[p] = (v[p] - mx) & MASK
            y = v[p]
        z = v[n - 1]
        mx = (((z >> 5) ^ (y << 2)) + ((y >> 3) ^ (z << 4))) ^ ((total ^ y) + (k[0 ^ e] ^ z))
        v[0] = (v[0] - mx) & MASK
        y = v[0]
        total = (total - DELTA) & MASK
    return to_bytes(v)

if __name__ == "__main__":
    src, dst = sys.argv[1], sys.argv[2]
    key = b"fdL/X2CBpMD7P8i4"
    raw = open(src, "rb").read()
    out = xxtea_decrypt(raw, key)
    open(dst, "wb").write(out)
    head = out[:64]
    print("len", len(out), "head", head[:32])
