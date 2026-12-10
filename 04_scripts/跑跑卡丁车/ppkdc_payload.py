#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""跑跑卡丁车 · 签名块载荷容器（SXYL，与 Cargo.java 严格一致）

布局：magic "SXYL" | count u32 |
      [nameLen u16 | name | rawLen u64 | defLen u64 | raw-deflate bytes] ...

用法：
  python3 04_scripts/跑跑卡丁车/ppkdc_payload.py build \
    --dex 13_scratch/ppkdc_1482/sig/runtime_framework.dex \
    --so 13_scratch/ppkdc_1482/libs/arm64-v8a/libstarry_magic.so \
    --out 13_scratch/ppkdc_1482/sig/cargo_enc.bin

注：so 静态链 STL（Application_ppkdc.mk，APP_STL=c++_static），
    NEEDED 里不再有 libc++_shared.so，正常构建**不要**再带 --cxx；
    进程 data 目录里的 libc++_shared 只会在「找不到依赖」时帮倒忙定位问题，不是必需件。
    输出容器整体 XOR 0xA5（1.48.2 ACE 静态扫描签名块载荷）。
"""
import argparse
import struct
import zlib

MAGIC = b"SXYL"
# 1.48.2 起 ACE 静态扫描签名块载荷（真实 cargo 触发 libtersafe 崩溃；空/随机载荷正常）
# ⇒ 容器整体 XOR 0xA5，运行时由 Cargo.java 解密后再解析。
XOR_KEY = 0xA5


def deflate(data):
    co = zlib.compressobj(9, zlib.DEFLATED, -15)
    out = co.compress(data) + co.flush()
    return data if len(out) >= len(data) else out


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("build")
    p.add_argument("--dex", required=True)
    p.add_argument("--so", required=True)
    p.add_argument("--cxx", default=None,
                   help="可选：仅当 so 仍动态依赖 libc++_shared 时才需要；"
                        "静态 STL 构建不要传")
    p.add_argument("--out", required=True)
    a = ap.parse_args()

    items = [
        ("classes.dex", open(a.dex, "rb").read()),
        ("libstarry_magic.so", open(a.so, "rb").read()),
    ]
    if a.cxx:
        items.append(("libc++_shared.so", open(a.cxx, "rb").read()))
        print("  WARN: 仍带 libc++_shared.so —— 确认 so 的 NEEDED 真的需要它")
    body = bytearray()
    for name, raw in items:
        nb = name.encode("utf-8")
        comp = deflate(raw)
        body += struct.pack("<H", len(nb)) + nb
        body += struct.pack("<QQ", len(raw), len(comp))
        body += comp
        print("  %-24s raw=%d comp=%d" % (name, len(raw), len(comp)))
    blob = MAGIC + struct.pack("<I", len(items)) + bytes(body)
    blob = bytes(b ^ XOR_KEY for b in blob)
    open(a.out, "wb").write(blob)
    print("cargo -> %s (%d bytes, xor=0x%02X)" % (a.out, len(blob), XOR_KEY))


if __name__ == "__main__":
    main()
