#!/usr/bin/env python3
# script-policy: {"purpose":"战双帕弥什 · 把运行时 .data.rel.ro 回填进 libil2cpp.so，供 Il2CppDumper 还原方法指针","inputs":"官方 libil2cpp.so + 从 /proc/<pid>/mem 导出的 .data.rel.ro 区间","outputs":"--out 指定的 so_filled.so","boundary":"只做本地文件回填，不写设备内存","evidence":"10_docs/战双帕弥什/路线锁定.md §S1"}
"""战双帕弥什 · .data.rel.ro 内存回填生成 so_filled.so。

  python zspms_fill_so.py --so <libil2cpp.so> --relro <relro.bin> --out <so_filled.so>
                          [--file-off 0x9d51a90]
"""
import argparse, os, sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--so", required=True)
    ap.add_argument("--relro", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--file-off", default="0x9d51a90")
    ap.add_argument("--load-base", default="0x400024400000", help="libil2cpp 在进程里的映射基址；给 0 表示不做地址归一")
    ap.add_argument("--so-size", type=int, default=0, help="用于判断指针是否落在本 so 内，0 表示取文件长度")
    ap.add_argument("--data", default="0xa3b21f0:0x6436a8", help="额外做地址归一的数据段 file_off:size（可留空）")
    a = ap.parse_args()
    off = int(a.file_off, 16)
    data = bytearray(open(a.so, "rb").read())
    rel = open(a.relro, "rb").read()
    if off + len(rel) > len(data):
        raise SystemExit("relro 区间越界")
    base = int(a.load_base, 16)
    if base:
        import struct
        so_size = a.so_size or len(data)
        buf = bytearray(rel)
        fixed = 0
        for i in range(0, len(buf) - 7, 8):
            v = struct.unpack_from("<Q", buf, i)[0]
            if base <= v < base + so_size:
                struct.pack_into("<Q", buf, i, v - base)
                fixed += 1
        rel = bytes(buf)
        print("地址归一: %d 个指针 - 0x%x" % (fixed, base))
    data[off:off + len(rel)] = rel
    if a.data:
        d_off, d_size = [int(x, 16) for x in a.data.split(":")]
        base2 = int(a.load_base, 16)
        if base2:
            import struct
            so_size2 = a.so_size or len(data)
            seg = bytearray(data[d_off:d_off + d_size])
            fixed2 = 0
            for i in range(0, len(seg) - 7, 8):
                v = struct.unpack_from("<Q", seg, i)[0]
                if base2 <= v < base2 + so_size2:
                    struct.pack_into("<Q", seg, i, v - base2)
                    fixed2 += 1
            data[d_off:d_off + d_size] = seg
            print("地址归一(.data): %d 个指针" % fixed2)
    open(a.out, "wb").write(data)
    nz = sum(1 for b in rel if b) / len(rel)
    print("filled %d B @0x%x (mem nonzero %.3f) -> %s (%d B)" % (len(rel), off, nz, a.out, len(data)))


if __name__ == "__main__":
    main()
