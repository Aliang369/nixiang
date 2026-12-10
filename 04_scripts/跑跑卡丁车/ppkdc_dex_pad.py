#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""把一棵 smali 树编成 dex，并用 Pad 类精确补齐到官方 dex 的原始长度。

用法：
  python3 04_scripts/跑跑卡丁车/ppkdc_dex_pad.py \
      --tree 13_scratch/ppkdc_1482/sig/d3nd --target-size 602064 \
      --pad-class com/starry/ppkdcpad/Pad --out 13_scratch/ppkdc_1482/sig/p3.dex
"""
import argparse
import os
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
SMALI = os.path.join(ROOT, "01_tools", "smali", "smali-fat.jar")
JAVA = os.environ.get("NIXIANG_JAVA", "java")


def write_pad(path, cls, n):
    body = "A" * n
    src = (".class public final L%s;\n"
           ".super Ljava/lang/Object;\n\n"
           ".method public static pad()Ljava/lang/String;\n"
           "    .registers 1\n\n"
           '    const-string v0, "%s"\n\n'
           "    return-object v0\n"
           ".end method\n") % (cls, body)
    with open(path, "w", encoding="utf-8") as f:
        f.write(src)


def assemble(tree, out):
    if os.path.exists(out):
        os.remove(out)
    r = subprocess.run([JAVA, "-jar", SMALI, "a", "-a", "33", "-o", out, tree],
                       capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout[-1500:] + "\n" + r.stderr[-1500:] + "\n")
        raise SystemExit("smali assemble failed")
    return os.path.getsize(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tree", required=True)
    ap.add_argument("--target-size", type=int, required=True)
    ap.add_argument("--pad-class", default="com/starry/ppkdcpad/Pad")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()

    pad_file = os.path.join(a.tree, a.pad_class + ".smali")
    os.makedirs(os.path.dirname(pad_file), exist_ok=True)
    n = int(os.environ.get("PAD_HINT", "0"))
    size = 0
    for i in range(12):
        write_pad(pad_file, a.pad_class, n)
        size = assemble(a.tree, a.out)
        delta = a.target_size - size
        print("[pad] iter=%d pad_len=%d size=%d delta=%d" % (i, n, size, delta))
        if delta == 0:
            break
        if delta < 0 and n + delta < 0:
            raise SystemExit("需要缩短 %d B，但 pad 已为 0" % (-delta))
        n += delta
    else:
        raise SystemExit("pad 未收敛")
    if size != a.target_size:
        raise SystemExit("size=%d != target=%d" % (size, a.target_size))
    print("[ok] %s %d B" % (a.out, size))


if __name__ == "__main__":
    main()
