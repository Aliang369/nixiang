#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""跑跑卡丁车 1.48.2 定制版（ppkdc1）— 产物自检。

检查项：
  A. zip 条目名称/顺序与底包完全一致；除 META-INF 外所有条目的
     (method, crc, csz, usz) 与底包一致（等长覆盖；CRC 保持官方值属预期）
  B. 签名块 PPKD 存在；XOR 0xA5 后为 SXYL 容器，条目 classes.dex / libstarry_magic.so
     的 raw 大小与 --framework-dex / --so 一致且解压后逐字节相同
  C. classes2.dex / classes3.dex 的 raw-deflate 解压结果与 --p2/--p3 逐字节相同
"""
import argparse
import hashlib
import os
import struct
import sys
import zlib

XOR_KEY = 0xA5
PAIR_ID = b"PPKD"


def fail(msg):
    print("FAIL: " + msg)
    raise SystemExit(1)


def zip_entries(path):
    d = open(path, "rb").read()
    eocd = d.rfind(b"PK\x05\x06")
    if eocd < 0:
        fail("no EOCD in " + path)
    total = struct.unpack_from("<H", d, eocd + 10)[0]
    cd = struct.unpack_from("<I", d, eocd + 16)[0]
    p = cd
    out = []
    for _ in range(total):
        if d[p:p + 4] != b"PK\x01\x02":
            fail("bad central directory at %d" % p)
        method = struct.unpack_from("<H", d, p + 10)[0]
        crc, csz, usz = struct.unpack_from("<III", d, p + 16)
        nl, el, cl = struct.unpack_from("<HHH", d, p + 28)
        lho = struct.unpack_from("<I", d, p + 42)[0]
        name = bytes(d[p + 46:p + 46 + nl]).decode("utf-8", "replace")
        out.append({"name": name, "method": method, "crc": crc,
                    "csz": csz, "usz": usz, "lho": lho})
        p += 46 + nl + el + cl
    return out, d


def read_entry_raw(d, ent):
    lho = ent["lho"]
    if d[lho:lho + 4] != b"PK\x03\x04":
        fail("bad local header for " + ent["name"])
    nl, el = struct.unpack_from("<HH", d, lho + 26)
    off = lho + 30 + nl + el
    raw = d[off:off + ent["csz"]]
    if ent["method"] == 0:
        return raw
    if ent["method"] == 8:
        return zlib.decompress(raw, -15)
    fail("unsupported method %d for %s" % (ent["method"], ent["name"]))


def read_sigblock_pair(d, pair_id):
    eocd = d.rfind(b"PK\x05\x06")
    cd = struct.unpack_from("<I", d, eocd + 16)[0]
    if d[cd - 16:cd] != b"APK Sig Block 42":
        fail("no APK Signing Block")
    size = struct.unpack_from("<Q", d, cd - 24)[0]
    start = cd - size - 8
    p = start + 8
    end = cd - 24
    while p + 12 <= end:
        ln = struct.unpack_from("<Q", d, p)[0]
        pid = d[p + 8:p + 12]
        val = d[p + 12:p + 8 + ln]
        if pid == pair_id:
            return val
        p += 8 + ln
    return None


def parse_sxyl(dec):
    if dec[:4] != b"SXYL":
        fail("payload magic != SXYL")
    cnt = struct.unpack_from("<I", dec, 4)[0]
    p = 8
    items = {}
    for _ in range(cnt):
        nl = struct.unpack_from("<H", dec, p)[0]
        p += 2
        name = dec[p:p + nl].decode("utf-8")
        p += nl
        rawlen, deflen = struct.unpack_from("<QQ", dec, p)
        p += 16
        comp = dec[p:p + deflen]
        p += deflen
        raw = comp if deflen == rawlen else zlib.decompress(comp, -15)
        if len(raw) != rawlen:
            fail("payload raw length mismatch: " + name)
        items[name] = raw
    if p != len(dec):
        fail("payload trailing bytes: %d != %d" % (p, len(dec)))
    return items


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--apk", required=True)
    ap.add_argument("--base", required=True)
    ap.add_argument("--framework-dex", required=True)
    ap.add_argument("--so", required=True)
    ap.add_argument("--p2", default=None)
    ap.add_argument("--p3", default=None)
    a = ap.parse_args()

    eb, db = zip_entries(a.base)
    ef, df = zip_entries(a.apk)
    if len(eb) != len(ef):
        fail("entry count %d != base %d" % (len(ef), len(eb)))
    if [x["name"] for x in eb] != [x["name"] for x in ef]:
        fail("entry names/order differ from base")
    non_meta_diff = []
    meta_diff = []
    for b, f in zip(eb, ef):
        if b["name"] == f["name"] and (b["method"], b["crc"], b["csz"], b["usz"]) == \
                (f["method"], f["crc"], f["csz"], f["usz"]):
            continue
        if b["name"].startswith("META-INF/"):
            meta_diff.append(b["name"])
        else:
            non_meta_diff.append(b["name"])
    if non_meta_diff:
        fail("non-META-INF entries changed: %s" % ", ".join(non_meta_diff[:10]))
    print("PASS [zip] entries=%d names/order identical; changed=%d (META-INF only)"
          % (len(ef), len(meta_diff)))

    # B. PPKD payload
    val = read_sigblock_pair(df, PAIR_ID)
    if val is None:
        fail("PPKD pair not found")
    dec = bytes(b ^ XOR_KEY for b in val)
    items = parse_sxyl(dec)
    want_dex = open(a.framework_dex, "rb").read()
    want_so = open(a.so, "rb").read()
    if items.get("classes.dex") != want_dex:
        fail("payload classes.dex != framework dex")
    if items.get("libstarry_magic.so") != want_so:
        fail("payload libstarry_magic.so != built so")
    print("PASS [PPKD] enc=%d B; SXYL classes.dex=%d B sha256=%s; so=%d B sha256=%s"
          % (len(val), len(want_dex), hashlib.sha256(want_dex).hexdigest()[:16],
             len(want_so), hashlib.sha256(want_so).hexdigest()[:16]))

    # C. classes2/3 content
    by_name = {x["name"]: x for x in ef}
    for name, ref in (("classes2.dex", a.p2), ("classes3.dex", a.p3)):
        if not ref:
            continue
        got = read_entry_raw(df, by_name[name])
        if got != open(ref, "rb").read():
            fail("%s inflated content != %s" % (name, ref))
        if len(got) != by_name[name]["usz"]:
            fail("%s usz mismatch" % name)
        print("PASS [%s] usz=%d content sha256=%s"
              % (name, len(got), hashlib.sha256(got).hexdigest()[:16]))
    print("VERIFY OK")


if __name__ == "__main__":
    main()
