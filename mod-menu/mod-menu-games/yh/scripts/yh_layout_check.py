#!/usr/bin/env python3
"""异环 1.6.0 · ACE 布局指纹门禁（复用蓝色星原 1.0.1 实测判据）。

判据：
  1) 条目总数/名字/顺序与官方包完全一致（1720 条，零增删）；
  2) 所有条目的 ZIP 字段（method/crc/csize/usize/flags/date_time）与官方包逐条一致；
  3) 内容只有 classes3.dex 允许不同（等长覆盖），其余条目解压后与官方逐字节一致；
  4) AndroidManifest.xml 与官方逐字节一致；
  5) 可选 --reference（如斌哥包）：条目集合与顺序一致。
读 classes3.dex 用 raw inflate（CRC 保留官方旧值，与蓝色星原/斌哥包同形态）。
"""
import argparse, hashlib, struct, sys, zipfile, zlib


def raw_read(path, info):
    with open(path, "rb") as f:
        f.seek(info.header_offset)
        h = f.read(30)
        if len(h) != 30:
            raise SystemExit("short local header: " + info.filename)
        nl, el = struct.unpack_from("<HH", h, 26)
        f.seek(info.header_offset + 30 + nl + el)
        comp = f.read(info.compress_size)
    if info.compress_type == 0:
        return comp
    return zlib.decompress(comp, -15)


def meta(i):
    return (i.compress_type, i.CRC, i.compress_size, i.file_size, i.flag_bits, i.date_time)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--reference", default=None)
    ap.add_argument("--changed", default="classes3.dex")
    a = ap.parse_args()
    changed_ok = set(x for x in a.changed.split(",") if x)
    zb, zf = zipfile.ZipFile(a.base), zipfile.ZipFile(a.out)
    ib, iff = zb.infolist(), zf.infolist()
    bad = 0
    if len(ib) != len(iff):
        print("FAIL entry count %d != %d" % (len(ib), len(iff)))
        bad += 1
    else:
        print("PASS entry count %d" % len(iff))
    changed = []
    lho_diffs = []
    for x, y in zip(ib, iff):
        if x.filename != y.filename:
            print("FAIL entry order/name %s != %s" % (x.filename, y.filename))
            bad += 1
            break
        if meta(x) != meta(y):
            print("FAIL metadata %s: %r != %r" % (x.filename, meta(x), meta(y)))
            bad += 1
        if x.header_offset != y.header_offset:
            lho_diffs.append(y.header_offset - x.header_offset)
        if x.filename in changed_ok:
            changed.append(x.filename)
            continue
        hb = hashlib.sha256(raw_read(a.base, x)).digest()
        hf = hashlib.sha256(raw_read(a.out, y)).digest()
        if hb != hf:
            print("FAIL content changed: " + x.filename)
            bad += 1
    if set(changed) != changed_ok:
        print("FAIL changed set %r != %r" % (changed, sorted(changed_ok)))
        bad += 1
    else:
        print("PASS only %s content changed (equal usize/csize)" % ",".join(sorted(changed_ok)))
    if "AndroidManifest.xml" in zb.namelist():
        if zf.read("AndroidManifest.xml") != zb.read("AndroidManifest.xml"):
            print("FAIL AndroidManifest.xml changed")
            bad += 1
        else:
            print("PASS AndroidManifest.xml byte-identical")
    print("INFO local-header offsets: identical" if not lho_diffs else "INFO local-header offsets shifted: n=%d min=%d max=%d (allowed)" % (len(lho_diffs), min(lho_diffs), max(lho_diffs)))
    if a.reference:
        zr = zipfile.ZipFile(a.reference)
        ir = zr.infolist()
        if [i.filename for i in ir] != [i.filename for i in iff]:
            print("FAIL reference entry set/order differs")
            bad += 1
        else:
            print("PASS reference entry set/order identical")
    print("RESULT:", "FAIL(%d)" % bad if bad else "PASS layout matches official ground truth")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
