#!/usr/bin/env python3
"""蓝色星原 · APK 布局指纹校验（ACE 出包门禁）

判据来源（10_docs/蓝色星原/实现与挂点.md §2 + 2026-12-01 实测校正）：
  ACE 校的是 zip 布局指纹，实测可交付形态必须满足：
    1) 条目总数与顺序不变（零条目增删）
    2) 非 META-INF 条目的 method / crc32 / csize / usize 与官方包**逐字段相同**
    3) META-INF 条目名字集合不变（内容随重签变化，豁免）
    4) lho（local header offset）允许整体平移 —— 重签 + 插签名块必然发生：
       实测 11-30 用户 L3 验收包与官方包相比，也是 10312 条 lho 差异、
       平移量最大 59168、单调台阶；因此 lho 只作「形态一致性」报告，
       并用 --reference（已验收包）判定是否与既有可交付形态零差异。

用法:
  python lsxyly_layout_check.py --base <官方包> --out <成品包> [--reference <已验收包>]
rc=0 通过；rc=1 任一 FAIL。
"""
import argparse, struct, sys

EOCD_SIG = b"PK\x05\x06"
CD_SIG = b"PK\x01\x02"
FIELDS = ("method", "crc", "csize", "usize", "lho")


def read_cd(path):
    with open(path, "rb") as f:
        f.seek(0, 2)
        size = f.tell()
        tail_len = min(size, 66000)
        f.seek(size - tail_len)
        tail = f.read(tail_len)
        i = tail.rfind(EOCD_SIG)
        if i < 0:
            raise SystemExit("EOCD not found: " + path)
        eocd_off = size - tail_len + i
        cd_off, = struct.unpack_from("<I", tail, i + 16)
        total, = struct.unpack_from("<H", tail, i + 10)
        f.seek(cd_off)
        cd = f.read(eocd_off - cd_off)
    entries, p = [], 0
    for _ in range(total):
        if cd[p:p + 4] != CD_SIG:
            raise SystemExit("bad central directory at %d" % p)
        method, = struct.unpack_from("<H", cd, p + 10)
        crc, = struct.unpack_from("<I", cd, p + 16)
        csz, = struct.unpack_from("<I", cd, p + 20)
        usz, = struct.unpack_from("<I", cd, p + 24)
        nlen, elen, clen = struct.unpack_from("<HHH", cd, p + 28)
        lho, = struct.unpack_from("<I", cd, p + 42)
        name = bytes(cd[p + 46:p + 46 + nlen]).decode("utf-8", "replace")
        entries.append((name, method, crc, csz, usz, lho))
        p += 46 + nlen + elen + clen
    return entries


def diff_fields(a, b, skip_lho):
    """返回 {字段: 差异条数}，跳过 META-INF 与（可选）lho。"""
    out = {}
    for x, y in zip(a, b):
        if x[0] != y[0]:
            raise SystemExit("条目名字/顺序不同: %s vs %s" % (x[0], y[0]))
        if x[0].startswith("META-INF/"):
            continue
        for i, n in enumerate(FIELDS):
            if n == "lho" and skip_lho:
                continue
            if x[i + 1] != y[i + 1]:
                out[n] = out.get(n, 0) + 1
    return out


def lho_report(a, b):
    d = [y[5] - x[5] for x, y in zip(a, b) if not x[0].startswith("META-INF/")]
    mono = all(d[i] <= d[i + 1] for i in range(len(d) - 1))
    return min(d), max(d), len(set(d)), mono


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--reference", default=None)
    a = ap.parse_args()

    base = read_cd(a.base)
    out = read_cd(a.out)
    bad = 0
    print("条目数 base=%d out=%d" % (len(base), len(out)))
    if len(base) != len(out):
        print("FAIL 条目数不同（ACE 零增删铁律）")
        bad += 1

    diffs = diff_fields(base, out, skip_lho=True)
    nonmeta = sum(1 for e in base if not e[0].startswith("META-INF/"))
    print("非 META-INF 条目 %d 条，核 method/crc/csize/usize" % nonmeta)
    if diffs:
        print("FAIL 内容字段与官方包不一致: %s" % diffs)
        bad += 1
    else:
        print("PASS 内容字段与官方包逐条一致（crc/csize/usize/method）")

    meta_b = sorted(e[0] for e in base if e[0].startswith("META-INF/"))
    meta_o = sorted(e[0] for e in out if e[0].startswith("META-INF/"))
    print("META-INF 条目 %d 条，名字集合%s" % (len(meta_b), "一致" if meta_b == meta_o else "不同"))
    if meta_b != meta_o:
        bad += 1

    lo, hi, kinds, mono = lho_report(base, out)
    print("lho 平移: min=%d max=%d 取值种类=%d 单调台阶=%s（重签固有，不作 FAIL）" % (lo, hi, kinds, mono))

    if a.reference:
        ref = read_cd(a.reference)
        rd = diff_fields(ref, out, skip_lho=False)
        print("对照已验收包 %s: 条目数 %d" % (a.reference.split("/")[-1], len(ref)))
        if rd:
            print("FAIL 与已验收形态不一致: %s" % rd)
            bad += 1
        else:
            print("PASS 与已验收包形态零差异（含 lho）")

    print("RESULT: %s" % ("FAIL (%d 项)" % bad if bad else "PASS 布局指纹符合 ACE 可交付形态"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
