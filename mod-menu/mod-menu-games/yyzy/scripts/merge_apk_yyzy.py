#!/usr/bin/env python3
"""月圆之夜 1.6.30.5 星光版：原地替换 classes.dex 压缩流。

MHP 启动校验读取 ZIP 本地/中央头里的 classes.dex CRC、压缩长度和原始大小；
本脚本把新的 deflate 流按原压缩长度原位写回，保留官方本地/中央头字段不变，
Android/ART 读取解压后的新 dex，MHP 看到的仍是官方头元数据。
"""
import argparse, struct, zipfile, zlib

RAW_SIZE = 8912508
COMP_SIZE = 3547471
EXPECT_CRC = 0x9AFFAE9E

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--apk", required=True)
    ap.add_argument("--classes-stream", required=True)
    ap.add_argument("--classes-dex", required=True)
    a = ap.parse_args()
    stream = open(a.classes_stream, "rb").read()
    dex = open(a.classes_dex, "rb").read()
    if len(stream) != COMP_SIZE:
        raise SystemExit("classes stream length %d != %d" % (len(stream), COMP_SIZE))
    if len(dex) != RAW_SIZE:
        raise SystemExit("classes dex length %d != %d" % (len(dex), RAW_SIZE))
    if zlib.decompress(stream, -15) != dex:
        raise SystemExit("classes stream does not inflate to classes dex")
    with zipfile.ZipFile(a.apk) as z:
        info = z.getinfo("classes.dex")
    if info.compress_type != zipfile.ZIP_DEFLATED:
        raise SystemExit("classes.dex not deflated")
    if (info.compress_size, info.file_size, info.CRC) != (COMP_SIZE, RAW_SIZE, EXPECT_CRC):
        raise SystemExit("official classes.dex zip metadata mismatch: csize=%d usize=%d crc=0x%08x" % (info.compress_size, info.file_size, info.CRC))
    with open(a.apk, "r+b") as f:
        f.seek(info.header_offset)
        h = f.read(30)
        if len(h) != 30 or h[:4] != b"PK\x03\x04": raise SystemExit("bad local header")
        nl, el = struct.unpack_from("<HH", h, 26)
        f.seek(info.header_offset + 30)
        if f.read(nl) != b"classes.dex": raise SystemExit("local entry name changed")
        dataoff = info.header_offset + 30 + nl + el
        f.seek(dataoff)
        f.write(stream)
        # ensure bytes after stream are still next entry magic (no offset movement)
        tail = f.read(4)
    print("patched classes.dex in place dataoff=0x%x csize=%d usize=%d crc=0x%08x next=%r" % (dataoff, info.compress_size, info.file_size, info.CRC, tail))

if __name__ == "__main__":
    main()
