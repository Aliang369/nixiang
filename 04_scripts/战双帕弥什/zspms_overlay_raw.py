#!/usr/bin/env python3
# script-policy: {"purpose":"战双帕弥什 · 把等长 dex 原地压进官方包（raw deflate，长度/CRC 字段不动）","inputs":"官方 APK + 等长 dex（usch 必须等于官方 usz）","outputs":"--out 指定的 APK（仅该条目压缩流被替换，CD 未改）","boundary":"不签名、不插 cargo、不动 CD/CRC/usz/csz","evidence":"10_docs/战双帕弥什/路线锁定.md §5.5"}
"""战双帕弥什 · 等长 dex 原地覆盖（未签名形态）。

与 zspms_dex_pack.py 的区别：本脚本接收已组装好的等长 dex，负责
  (1) 把 deflate 流补到官方 csize；
  (2) 若补不齐（余数非 5 的倍数），微调 dex 里 Pad 字符串的最后一个字符
      —— ASCII 单字节替换，长度不变 —— 再重试，直到落点对齐。
用法:
  python zspms_overlay_raw.py --dex <等长dex> --base <官方包> --out <apk> [--entry classes3.dex]
"""
import argparse, os, struct, sys, zlib

EOCD = b"PK\x05\x06"


def find_entry(data, name):
    eocd = data.rfind(EOCD)
    if eocd < 0:
        raise SystemExit("no EOCD")
    cd_off = struct.unpack_from("<I", data, eocd + 16)[0]
    total = struct.unpack_from("<H", data, eocd + 10)[0]
    p = cd_off
    for _ in range(total):
        if data[p:p + 4] != b"PK\x01\x02":
            raise SystemExit("bad CD")
        method, = struct.unpack_from("<H", data, p + 10)
        csz, usz = struct.unpack_from("<II", data, p + 20)
        nl, el, cl = struct.unpack_from("<HHH", data, p + 28)
        nm = bytes(data[p + 46:p + 46 + nl]).decode("utf-8", "replace")
        lho, = struct.unpack_from("<I", data, p + 42)
        if nm == name:
            return lho, csz, usz, method
        p += 46 + nl + el + cl
    raise SystemExit("entry not found: " + name)


def deflate_to_exact(buf, target):
    """长度恰为 target 的 raw deflate；0 字节 stored 块补齐（内容不变）。"""
    for level in range(9, 0, -1):
        for strat in (zlib.Z_DEFAULT_STRATEGY, zlib.Z_FIXED, zlib.Z_RLE, zlib.Z_HUFFMAN_ONLY):
            for ml in (9, 8):
                co = zlib.compressobj(level, zlib.DEFLATED, -15, ml, strat)
                s = co.compress(buf) + co.flush(zlib.Z_SYNC_FLUSH)
                r = target - len(s)
                if r >= 5 and r % 5 == 0:
                    return (s + b"\x00\x00\x00\xff\xff" * (r // 5))[:-5] + b"\x01\x00\x00\xff\xff"
    return None


def try_tweak(dex, target):
    """微调 Pad 字符串末字符（ASCII），让压缩长度落到 target 的对齐点上。"""
    run = dex.rfind(b"A" * 4096)
    if run < 0:
        return None, None
    pos = run + 4096 - 1
    for v in range(0x21, 0x7F):
        if v == ord("A"):
            continue
        buf = bytearray(dex)
        buf[pos] = v
        b = bytes(buf)
        comp = deflate_to_exact(b, target)
        if comp is not None and zlib.decompress(comp, -15) == b:
            return b, comp
    return None, None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dex", required=True)
    ap.add_argument("--base", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--entry", default="classes3.dex")
    a = ap.parse_args()

    data = bytearray(open(a.base, "rb").read())
    lho, csz, usz, method = find_entry(data, a.entry)
    dex = open(a.dex, "rb").read()
    if method != 8:
        raise SystemExit("entry not deflated")
    if len(dex) != usz:
        raise SystemExit("dex %d != official usz %d" % (len(dex), usz))

    comp = deflate_to_exact(dex, csz)
    if comp is None:
        print("[tweak] 直接补齐失败，微调 padding 字符…")
        dex, comp = try_tweak(dex, csz)
        if comp is None:
            raise SystemExit("tweak 也失败：目标 csize 与该 dex 不对齐")
        open(a.dex, "wb").write(dex)
        print("[tweak] 已写入微调后的 dex: %s" % a.dex)
    if zlib.decompress(comp, -15) != dex:
        raise SystemExit("inflate 不一致")

    nl, el = struct.unpack_from("<HH", data, lho + 26)
    doff = lho + 30 + nl + el
    data[doff:doff + csz] = comp
    open(a.out, "wb").write(data)
    print("ok -> %s entry=%s csz=%d usz=%d（CD 未改）" % (a.out, a.entry, csz, usz))


if __name__ == "__main__":
    main()
