#!/usr/bin/env python3
"""遗弃之地 · 签名块载荷容器（自有格式 YQZD，与 Cargo.java 严格一致）

布局（全部小端，与 loader_src/.../Cargo.java 严格一致）：
  magic  "YQZD"                      4
  count  u32                         4
  条目:  nameLen u16 | name | rawLen u64 | defLen u64 | data(raw deflate 或 stored)

用法：
  python yqzd_payload.py build --dex <framework.dex> --so <libstarry_magic.so> --out cargo.bin
  python lsxyly_payload.py list  --file cargo.bin
"""
import argparse, os, struct, sys, zlib

MAGIC = b"YQZD"


def deflate(data):
    co = zlib.compressobj(9, zlib.DEFLATED, -15)
    out = co.compress(data) + co.flush()
    return data if len(out) >= len(data) else out


def cmd_build(a):
    items = [("classes.dex", open(a.dex, "rb").read()), ("libstarry_magic.so", open(a.so, "rb").read())]
    body = bytearray()
    for name, raw in items:
        nb = name.encode("utf-8")
        comp = deflate(raw)
        body += struct.pack("<H", len(nb)) + nb
        body += struct.pack("<QQ", len(raw), len(comp))
        body += comp
        print("  %-24s raw=%d comp=%d" % (name, len(raw), len(comp)))
    blob = MAGIC + struct.pack("<I", len(items)) + bytes(body)
    with open(a.out, "wb") as f:
        f.write(blob)
    print("cargo -> %s (%d bytes)" % (a.out, len(blob)))


def cmd_list(a):
    d = open(a.file, "rb").read()
    if d[:4] != MAGIC:
        raise SystemExit("bad magic")
    n = struct.unpack_from("<I", d, 4)[0]
    print("magic OK count=%d size=%d" % (n, len(d)))
    p = 8
    for _ in range(n):
        nl = struct.unpack_from("<H", d, p)[0]
        p += 2
        name = d[p:p + nl].decode("utf-8")
        p += nl
        raw, comp = struct.unpack_from("<QQ", d, p)
        p += 16
        data = d[p:p + comp]
        p += comp
        ok = (comp == raw and len(data) == raw) or (comp != raw and len(zlib.decompress(data, -15)) == raw)
        print("  %-24s raw=%d comp=%d payload_ok=%s" % (name, raw, comp, ok))


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("build"); p.add_argument("--dex", required=True); p.add_argument("--so", required=True)
    p.add_argument("--out", required=True); p.set_defaults(fn=cmd_build)
    p = sub.add_parser("list"); p.add_argument("--file", required=True); p.set_defaults(fn=cmd_list)
    a = ap.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
