#!/usr/bin/env python3
"""蔚蓝档案 3.0.2 星光版：原位替换 classes2.dex 压缩流（官方 ZIP 头 CRC/csize/usize 保留）。

与官方字节保真路线一致：ART 按 ZIP 本地头读取解压后的新 dex（dex 自身 sha1/adler32 已按新内容重算），
官方 ZIP 中央/本地头字段与全部条目偏移不变。
"""
import argparse
import struct
import zipfile
import zlib

ENTRY = "classes2.dex"
RAW_SIZE = 10158904
COMP_SIZE = 3814974
EXPECT_CRC = 0xBE3734C8


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--apk", required=True)
    ap.add_argument("--classes-stream", required=True)
    ap.add_argument("--classes-dex", required=True)
    a = ap.parse_args()
    stream = open(a.classes_stream, "rb").read()
    dex = open(a.classes_dex, "rb").read()
    if len(stream) != COMP_SIZE:
        raise SystemExit("classes2 stream length %d != %d" % (len(stream), COMP_SIZE))
    if len(dex) != RAW_SIZE:
        raise SystemExit("classes2 dex length %d != %d" % (len(dex), RAW_SIZE))
    if zlib.decompress(stream, -15) != dex:
        raise SystemExit("classes2 stream does not inflate to patched dex")
    with zipfile.ZipFile(a.apk) as z:
        before_offsets = {i.filename: i.header_offset for i in z.infolist()}
        info = z.getinfo(ENTRY)
    if info.compress_type != zipfile.ZIP_DEFLATED:
        raise SystemExit("classes2.dex not deflated")
    if (info.compress_size, info.file_size, info.CRC) != (COMP_SIZE, RAW_SIZE, EXPECT_CRC):
        raise SystemExit("official classes2.dex zip metadata mismatch: csize=%d usize=%d crc=0x%08x" % (info.compress_size, info.file_size, info.CRC))
    with open(a.apk, "r+b") as f:
        f.seek(info.header_offset)
        h = f.read(30)
        if len(h) != 30 or h[:4] != b"PK\x03\x04":
            raise SystemExit("bad local header")
        nl, el = struct.unpack_from("<HH", h, 26)
        f.seek(info.header_offset + 30)
        if f.read(nl) != ENTRY.encode("ascii"):
            raise SystemExit("local entry name changed")
        dataoff = info.header_offset + 30 + nl + el
        f.seek(dataoff)
        f.write(stream)
        tail = f.read(4)
    with zipfile.ZipFile(a.apk) as z:
        after_offsets = {i.filename: i.header_offset for i in z.infolist()}
    if before_offsets != after_offsets:
        raise SystemExit("entry header offsets shifted during in-place patch")
    print("patched classes2.dex in place dataoff=0x%x csize=%d usize=%d crc=0x%08x next=%r" % (dataoff, COMP_SIZE, RAW_SIZE, EXPECT_CRC, tail))


if __name__ == "__main__":
    main()
