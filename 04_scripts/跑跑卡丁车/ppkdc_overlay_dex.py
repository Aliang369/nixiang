#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""跑跑卡丁车 · 等长 dex 覆盖（官方 zip 布局零改动）

只把指定 entry 的 deflated 数据区替换成新 dex 的 raw deflate 流：
  - CD / local header 的 method / crc / csz / usz / lho 全部保持官方原值
  - 新压缩流长度精确等于官方 csz；解压后长度精确等于官方 usz

用法：
  python3 04_scripts/跑跑卡丁车/ppkdc_overlay_dex.py \
    --base 02_apks/跑跑卡丁车/跑跑卡丁车_1.48.2_vc1608_原版.apk \
    --entry classes2.dex=13_scratch/ppkdc_1482/sig/p2.dex \
    --entry classes3.dex=13_scratch/ppkdc_1482/sig/p3.dex \
    --out 13_scratch/ppkdc_1482/sig/base_overlay.apk
"""
import argparse
import struct
import sys
import zlib


def deflate_to_exact(buf, target):
    best = None
    for level in range(9, 0, -1):
        for strat in (zlib.Z_DEFAULT_STRATEGY, zlib.Z_FIXED, zlib.Z_RLE, zlib.Z_HUFFMAN_ONLY):
            for ml in (9, 8):
                co = zlib.compressobj(level, zlib.DEFLATED, -15, ml, strat)
                s = co.compress(buf) + co.flush(zlib.Z_SYNC_FLUSH)
                r = target - len(s)
                if r >= 5 and r % 5 == 0:
                    return (s + b"\x00\x00\x00\xff\xff" * (r // 5))[:-5] + b"\x01\x00\x00\xff\xff"
                if best is None or (0 <= target - len(s) < target - len(best[1])):
                    best = (level, s)
    raise SystemExit("no deflate padding match (target=%d, best=%d)" %
                     (target, len(best[1]) if best else -1))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--entry", action="append", required=True,
                    help="name=path，可重复")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()

    wanted = {}
    for spec in a.entry:
        name, path = spec.split("=", 1)
        wanted[name] = path

    d = bytearray(open(a.base, "rb").read())
    eocd = d.rfind(b"PK\x05\x06")
    if eocd < 0:
        raise SystemExit("no EOCD")
    cd = struct.unpack_from("<I", d, eocd + 16)[0]
    total = struct.unpack_from("<H", d, eocd + 10)[0]
    p = cd
    hit = 0
    for _ in range(total):
        if d[p:p + 4] != b"PK\x01\x02":
            raise SystemExit("bad central directory")
        method, = struct.unpack_from("<H", d, p + 10)
        csz, usz = struct.unpack_from("<II", d, p + 20)
        nl, el, cl = struct.unpack_from("<HHH", d, p + 28)
        lho, = struct.unpack_from("<I", d, p + 42)
        name = bytes(d[p + 46:p + 46 + nl]).decode("utf-8", "replace")
        if name in wanted:
            dex = open(wanted[name], "rb").read()
            if len(dex) != usz:
                raise SystemExit("%s size %d != official usz %d" % (name, len(dex), usz))
            if method != 8:
                raise SystemExit("%s not deflated (method=%d)" % (name, method))
            if dex[:4] != b"dex\n":
                raise SystemExit("%s not a dex" % name)
            lnl, lel = struct.unpack_from("<HH", d, lho + 26)
            off = lho + 30 + lnl + lel
            comp = deflate_to_exact(dex, csz)
            if zlib.decompress(comp, -15) != dex:
                raise SystemExit("inflate check failed: " + name)
            d[off:off + csz] = comp
            hit += 1
            print("  covered %-14s off=%d csz=%d usz=%d" % (name, off, csz, usz))
        p += 46 + nl + el + cl
    if hit != len(wanted):
        raise SystemExit("covered %d/%d entries" % (hit, len(wanted)))
    open(a.out, "wb").write(d)
    print("ok -> %s (%d bytes)" % (a.out, len(d)))


if __name__ == "__main__":
    main()
