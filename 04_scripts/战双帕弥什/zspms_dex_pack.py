#!/usr/bin/env python3
# 战双帕弥什 4.9.1 · 等长 dex 打包器（沿用蓝原/雷霆同款算法）
#
# 作用：把一棵注入后的 smali 树编成 dex，并用 Pad 类把文件长度**精确补齐**到官方
#       classes2.dex 的原始长度；再把压缩流补到官方 compress_size，原地写回 APK。
#       —— CRC / uncompressed size / compress_size / CD 偏移 全部保持官方原值。
#
# 用法：
#   python3 ltzj_dex_pack.py --tree <smali根> --target-size 8473152 \
#       --base-apk <官方包> --out-apk <输出包> [--entry classes3.dex] [--pad-class com/starry/pad/Pad]
import argparse, os, struct, subprocess, sys, zlib

NIXIANG = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
SMALI_JAR = os.path.join(NIXIANG, "01_tools", "smali", "smali-fat.jar")
JAVA_BIN = os.environ.get("NIXIANG_JAVA", "java")


def write_pad(path, cls_pkg, n):
    body = "A" * n
    src = (".class public final L%s;\n"
           ".super Ljava/lang/Object;\n\n"
           ".method public static pad()Ljava/lang/String;\n"
           "    .registers 1\n\n"
           '    const-string v0, "%s"\n\n'
           "    return-object v0\n"
           ".end method\n") % (cls_pkg, body)
    with open(path, "w") as f:
        f.write(src)


def assemble(tree, out):
    if os.path.exists(out):
        os.remove(out)
    r = subprocess.run([JAVA_BIN, "-jar", SMALI_JAR, "a", "-a", "33", "-o", out, tree],
                       capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout[-1200:] + "\n" + r.stderr[-1200:] + "\n")
        raise SystemExit("smali assemble failed")
    return os.path.getsize(out)


def find_entry(data, name):
    eocd = data.rfind(b"PK\x05\x06")
    if eocd < 0:
        raise SystemExit("no EOCD")
    cd_off = struct.unpack_from("<I", data, eocd + 16)[0]
    total = struct.unpack_from("<H", data, eocd + 10)[0]
    p = cd_off
    for _ in range(total):
        if data[p:p + 4] != b"PK\x01\x02":
            raise SystemExit("bad central directory")
        method, = struct.unpack_from("<H", data, p + 10)
        csize, = struct.unpack_from("<I", data, p + 20)
        usize, = struct.unpack_from("<I", data, p + 24)
        nlen, elen, clen = struct.unpack_from("<HHH", data, p + 28)
        nm = bytes(data[p + 46:p + 46 + nlen])
        lho, = struct.unpack_from("<I", data, p + 42)
        if nm == name.encode():
            return lho, csize, usize, method
        p += 46 + nlen + elen + clen
    raise SystemExit("entry not found: " + name)


def deflate_to_exact(buf, target):
    """返回长度恰为 target 的 raw deflate 流（尾部用 0 字节 stored 块补齐，内容不变）。

    注意：块开销固定 5B，因此只能补齐 5 的倍数；补不齐时改用 zspms_overlay_raw.py
    （它会微调 Pad 字符让压缩长度落点对齐）。
    """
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
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tree", required=True)
    ap.add_argument("--target-size", type=int, required=True)
    ap.add_argument("--base-apk", required=True)
    ap.add_argument("--out-apk", required=True)
    ap.add_argument("--entry", default="classes3.dex")
    ap.add_argument("--pad-class", default="com/starry/pad/Pad")
    ap.add_argument("--work-dex", default=os.path.join(NIXIANG, "13_scratch", "zspms_pad.dex"))
    ap.add_argument("--assemble-only", action="store_true")
    a = ap.parse_args()

    pad_file = os.path.join(a.tree, a.pad_class + ".smali")
    os.makedirs(os.path.dirname(pad_file), exist_ok=True)

    n = int(os.environ.get("PAD_HINT", str(max(a.target_size - 2400000, 0))))
    size = 0
    for i in range(8):
        write_pad(pad_file, a.pad_class, n)
        size = assemble(a.tree, a.work_dex)
        d = a.target_size - size
        print("[pad] iter=%d len=%d size=%d delta=%d" % (i, n, size, d))
        if d == 0:
            break
        n += d
        if n < 0:
            raise SystemExit("pad length negative")
    else:
        raise SystemExit("pad did not converge")

    dex = open(a.work_dex, "rb").read()
    if len(dex) != a.target_size:
        raise SystemExit("dex size mismatch")
    if a.assemble_only:
        print("[ok] assemble-only: %s (%d B)" % (a.work_dex, len(dex)))
        return

    data = bytearray(open(a.base_apk, "rb").read())
    lho, csize, usize, method = find_entry(data, a.entry)
    if method != 8:
        raise SystemExit("entry not deflated")
    if usize != a.target_size:
        raise SystemExit("official usize %d != target %d" % (usize, a.target_size))
    nl, el = struct.unpack_from("<HH", data, lho + 26)
    doff = lho + 30 + nl + el
    comp = deflate_to_exact(dex, csize)
    if zlib.decompress(comp, -15) != dex:
        raise SystemExit("inflate check failed")
    data[doff:doff + csize] = comp
    open(a.out_apk, "wb").write(data)
    print("[ok] %s entry=%s csize=%d usize=%d (CD untouched)" % (a.out_apk, a.entry, csize, usize))


if __name__ == "__main__":
    main()
