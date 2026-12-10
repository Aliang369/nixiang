#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""跑跑卡丁车 global-metadata.dat 解密（1.48.2）。

加密形态：前 8 字节为加密头（解密时写回标准 magic + 版本号），
offset 8..0x100 与 14 张表按 u32 ^ 0x66666666 还原；
strings / methods / typeDefinitions 等其余表保持明文。

用法：
  python 04_scripts/跑跑卡丁车/ppkdc_metadata_dec.py \
      --in 13_scratch/ppkdc_1482/global-metadata.dat \
      --out 13_scratch/ppkdc_1482/global-metadata.dec.dat
"""

import argparse
import struct
import sys

KEY = 0x66666666
MAGIC = 0xFAB11BAF
HEADER_SIZE = 0x100
HEADER_PAIRS = 31

# 标准 v27 表顺序里被加密的 14 张表（其余表为明文）
ENC_TABLES = (0, 3, 4, 6, 7, 8, 14, 17, 18, 20, 21, 22, 23, 24)


def xor_u32(buf, start, end):
    """按 u32 异或 [start, end)，end 不含；区间必须 4 字节对齐。"""
    if start % 4 or end % 4:
        raise ValueError("unaligned range %d..%d" % (start, end))
    for off in range(start, end, 4):
        v = struct.unpack_from("<I", buf, off)[0] ^ KEY
        struct.pack_into("<I", buf, off, v)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--in", dest="inp", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--version", type=int, default=27,
                    help="metadata 版本号（默认 27）")
    args = ap.parse_args()

    buf = bytearray(open(args.inp, "rb").read())
    if len(buf) < HEADER_SIZE:
        sys.exit("metadata too small: %d" % len(buf))

    # 前 8 字节是加密头，解密后写回标准 magic + 版本号
    struct.pack_into("<Ii", buf, 0, MAGIC, args.version)
    xor_u32(buf, 8, HEADER_SIZE)
    magic, version = struct.unpack_from("<Ii", buf, 0)
    if magic != MAGIC:
        sys.exit("bad metadata magic: 0x%08X" % (magic & 0xFFFFFFFF))

    pairs = struct.unpack_from("<%dI" % (HEADER_PAIRS * 2), buf, 8)
    for idx in ENC_TABLES:
        off, size = pairs[idx * 2], pairs[idx * 2 + 1]
        if size <= 0:
            continue
        if off < HEADER_SIZE or off + size > len(buf):
            sys.exit("bad table %d: off=%d size=%d" % (idx, off, size))
        xor_u32(buf, off, off + size)

    open(args.out, "wb").write(buf)
    print("metadata v%d -> %s (%d bytes)" % (version, args.out, len(buf)))


if __name__ == "__main__":
    main()
