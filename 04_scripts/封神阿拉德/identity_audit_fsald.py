#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""封神阿拉德 身份字段写点扫描器（只读，dnfile，不联网、不改输入）。

用法（输入必须通过参数传入，脚本不内置任何绝对路径）:
  python3 04_scripts/封神阿拉德/identity_audit_fsald.py <Assembly-CSharp.dll> [--expect-sha <sha256>]

输出 TSV 列: field  token  opcode  file_offset  hit_index  owner_method  status
status 恒为 scanned（=机器扫描命中）；"已逐条阅读确认"子集见
README_身份证据_20261213.md 写点表，不在本脚本输出中标注。
判据: 对每个目标 FieldDef token，在整个文件镜像中查找
  stfld <tok> = 7D xx xx xx xx（小端），并用方法体起始区间归因所属方法。
局限: 归因基于"最后一次方法体起点<=命中偏移"的最佳推断；反射写入不在此列；
  逐条确认须对照 ilspycmd 定点反编译正文。
"""
import sys, struct, bisect, hashlib
import dnfile

FIELDS = [
    ("BeActor", "isMainActor"),
    ("BeActor", "isLocalActor"),
    ("BeEntity", "owner"),
    ("BeEntityData", "isSummonMonster"),
    ("BeEntityData", "isPet"),
    ("BeEntityData", "type"),
]
STFLD = 0x7D
LDFLD = 0x7B

def s(x):
    v = getattr(x, "value", x)
    if isinstance(v, (bytes, bytearray)):
        return v.decode("utf-8", "replace")
    return str(v) if v is not None else ""

def main(dll):
    p = dnfile.dnPE(dll)
    t = p.net.mdtables
    types = t.TypeDef.rows
    fields = t.Field.rows
    methods = t.MethodDef.rows

    def rowidx(lst):
        return [x.row_index for x in lst]

    def findtype(nm):
        for i, r in enumerate(types):
            if s(r.TypeName) == nm:
                return i
        return None

    def ftoken(tn, fname):
        ti = findtype(tn)
        fl = rowidx(types[ti].FieldList)
        fl2 = rowidx(types[ti + 1].FieldList)
        fs, fe = min(fl), (min(fl2) if fl2 else len(fields) + 1)
        for fi in range(fs, fe):
            if s(fields[fi - 1].Name) == fname:
                return 0x04000000 | fi
        return None

    owner = [None] * (len(methods) + 1)
    for i in range(len(types)):
        tn = s(types[i].TypeName)
        for mi in rowidx(types[i].MethodList):
            owner[mi] = tn + "::" + s(methods[mi - 1].Name)

    def rva2off(rva):
        for sec in p.sections:
            va = sec.VirtualAddress
            sz = max(sec.Misc_VirtualSize, sec.SizeOfRawData)
            if va <= rva < va + sz:
                return rva - va + sec.PointerToRawData
        return None

    data = p.__data__
    ranges = []
    for mi, m in enumerate(methods, 1):
        rva = m.Rva
        if not rva:
            continue
        off = rva2off(rva)
        if off is None:
            continue
        b = data[off]
        start = off + (1 if (b & 3) == 2 else 12)
        ranges.append((start, mi))
    ranges.sort()
    starts = [r[0] for r in ranges]

    def find(off):
        i = bisect.bisect_right(starts, off) - 1
        return ranges[i] if i >= 0 else None

    print("field\ttoken\topcode\tfile_offset\thit_index\towner_method\tstatus")
    for tn, fn in FIELDS:
        tok = ftoken(tn, fn)
        if tok is None:
            print(tn + "." + fn + "\tNONE\t-\t-\t-\t<token not found>\tscanned")
            continue
        for op, opname in ((STFLD, "stfld"), (LDFLD, "ldfld")):
            needle = bytes([op]) + struct.pack("<I", tok)
            idx = 0
            hits = 0
            while True:
                k = data.find(needle, idx)
                if k < 0:
                    break
                idx = k + 1
                hits += 1
                if opname == "stfld":
                    r = find(k)
                    om = owner[r[1]] if r else "<no method body>"
                    print(tn + "." + fn + "\t0x%08X\t%s\t0x%X\t%d\t%s\tscanned" % (tok, opname, k, hits, om))
            if opname == "ldfld":
                print(tn + "." + fn + "\t0x%08X\tldfld\t-\t%d\t<CountOnly>\tscanned" % (tok, hits))

EXIT_SHA_MISMATCH = 4


def file_sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(8 * 1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


if __name__ == "__main__":
    args = list(sys.argv[1:])
    expect = None
    if "--expect-sha" in args:
        i = args.index("--expect-sha")
        expect = args[i + 1]
        del args[i:i + 2]
    if len(args) != 1:
        sys.stderr.write("usage: identity_audit_fsald.py <Assembly-CSharp.dll> [--expect-sha <sha256>]\n")
        sys.exit(2)
    actual = file_sha256(args[0])
    sys.stderr.write("input_sha256=%s\n" % actual)
    if expect and actual != expect:
        sys.stderr.write("SHA_MISMATCH expect=%s\n" % expect)
        sys.exit(EXIT_SHA_MISMATCH)
    main(args[0])
