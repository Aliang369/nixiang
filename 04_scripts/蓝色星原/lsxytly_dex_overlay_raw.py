#!/usr/bin/env python3
# script-policy: {"purpose":"蓝色星原 1.0.1 · 用 dexsrc 里的三个等长 dex 覆盖官方包，重建 c163 形态（ACE 存活形态）","inputs":"02_apks/蓝色星原/promilia_1.0.1_official_taptap.apk（md5 51f55481…）、mod菜单/starry-mod-menu/libs_lsxytly/dexsrc/{classes.dex,classes3.dex,classes6.dex}","outputs":"--out 指定的 APK（条目字段/顺序与官方一致，仅三个 dex 内容替换）","boundary":"只做 raw deflate 原地覆盖；不动 CD/CRC/usz/csz；不签名、不插 cargo","evidence":"10_docs/蓝色星原/实现与挂点.md §2（ACE 只校 zip 布局）"}
"""蓝色星原 · 等长 dex 覆盖：官方包 + dexsrc → c163 形态（未签名）。

用法：
  python 04_scripts/蓝色星原/lsxytly_dex_overlay_raw.py \
      --base 02_apks/蓝色星原/promilia_1.0.1_official_taptap.apk \
      --dexdir mod菜单/starry-mod-menu/libs_lsxytly/dexsrc \
      --out 13_scratch/c163_rebuilt.apk
"""
import argparse, os, struct, sys, zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lsxytly_dex_pack import deflate_to_exact

ENTRIES = ("classes.dex", "classes3.dex", "classes6.dex")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--dexdir", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    d = bytearray(open(a.base, "rb").read())
    eocd = d.rfind(b"PK\x05\x06")
    if eocd < 0:
        raise SystemExit("no EOCD")
    cd = struct.unpack_from("<I", d, eocd + 16)[0]
    n = struct.unpack_from("<H", d, eocd + 10)[0]
    p, hit = cd, 0
    for _ in range(n):
        method, = struct.unpack_from("<H", d, p + 10)
        csz, usz = struct.unpack_from("<II", d, p + 20)
        nl, el, cl = struct.unpack_from("<HHH", d, p + 28)
        lho, = struct.unpack_from("<I", d, p + 42)
        name = bytes(d[p + 46:p + 46 + nl]).decode("utf-8", "replace")
        if name in ENTRIES:
            path = os.path.join(a.dexdir, name)
            if not os.path.isfile(path):
                raise SystemExit("missing " + path)
            dex = open(path, "rb").read()
            if len(dex) != usz:
                raise SystemExit("%s size %d != official usz %d" % (name, len(dex), usz))
            if method != 8:
                raise SystemExit("%s not deflated" % name)
            lnl, lel = struct.unpack_from("<HH", d, lho + 26)
            off = lho + 30 + lnl + lel
            comp = deflate_to_exact(dex, csz)
            if zlib.decompress(comp, -15) != dex:
                raise SystemExit("inflate check failed: " + name)
            d[off:off + csz] = comp
            hit += 1
            print("  covered %-14s off=%d csz=%d usz=%d" % (name, off, csz, usz))
        p += 46 + nl + el + cl
    if hit != len(ENTRIES):
        raise SystemExit("covered %d/%d entries" % (hit, len(ENTRIES)))
    open(a.out, "wb").write(d)
    print("ok -> %s (%d bytes)" % (a.out, os.path.getsize(a.out)))


if __name__ == "__main__":
    main()
