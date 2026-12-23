#!/usr/bin/env python3
"""生存33天：解密当前官方热更/内置 index.jsc 并输出指纹与明文分析输入。"""
import argparse
import hashlib
import pathlib
import zlib

import xxtea

KEY = b"c25d728a-a9d9-4c"
OLD_HOT_PLAIN = "1b0f7c780f8868c8a9d9ef0e432fd0472e58874ecbb5e3f03a741573ecdd3122"


def decrypt(path):
    enc = pathlib.Path(path).read_bytes()
    dec = xxtea.decrypt(enc, KEY, padding=False)
    plain = zlib.decompress(dec, 16 + zlib.MAX_WBITS)
    return enc, dec, plain


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--hot-jsc", required=True)
    ap.add_argument("--builtin-jsc", required=True)
    ap.add_argument("--out-dir", required=True)
    a = ap.parse_args()
    out = pathlib.Path(a.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    for label, src, name in (("hot", a.hot_jsc, "hot_plain.js"),
                             ("builtin", a.builtin_jsc, "builtin_plain.js")):
        enc, dec, plain = decrypt(src)
        dst = out / name
        dst.write_bytes(plain)
        print("%s_jsc size=%d sha256=%s" % (label, len(enc), hashlib.sha256(enc).hexdigest()))
        print("%s_plain size=%d sha256=%s path=%s" % (label, len(plain), hashlib.sha256(plain).hexdigest(), dst))
    print("old_v214_hot_plain_sha256=%s" % OLD_HOT_PLAIN)


if __name__ == "__main__":
    main()
