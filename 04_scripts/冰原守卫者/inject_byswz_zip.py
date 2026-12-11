#!/usr/bin/env python3
"""冰原守卫者 1.5.2 — 外科 zip 注入（只新增/替换指定条目）。

用法:
  python3 inject_byswz_zip.py \
    --official <官方APK> --manifest <新AndroidManifest.xml> \
    --classes2 <classes2.dex> --so <libstarry_magic.so> \
    --libcpp <libc++_shared.so> --crt <starlight.crt> --out <unsigned.apk>

保证:
  - 官方非签名条目逐条保留（CRC/size/compress_type 不变）；
  - classes.dex / resources.arsc / libil2cpp.so / libunity.so / libtolua.so /
    libmain.so / global-metadata.dat 逐文件 sha256 不变；
  - 删除 META-INF/MANIFEST.MF 与 *.SF/*.RSA/*.DSA/*.EC；
  - 新增 classes2.dex / lib/arm64-v8a/libstarry_magic.so /
    lib/arm64-v8a/libc++_shared.so / assets/certs/starlight.crt。
"""
import argparse
import copy
import hashlib
import os
import shutil
import sys
import zipfile

OFFICIAL_MD5 = "906491f2c72ad56b19d0d0d45063355d"
KEY_FILES = [
    "classes.dex",
    "resources.arsc",
    "lib/arm64-v8a/libil2cpp.so",
    "lib/arm64-v8a/libunity.so",
    "lib/arm64-v8a/libtolua.so",
    "lib/arm64-v8a/libmain.so",
    "assets/bin/Data/Managed/Metadata/global-metadata.dat",
]


def md5(path):
    h = hashlib.md5()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def is_signature(name):
    if name == "META-INF/MANIFEST.MF":
        return True
    if not name.startswith("META-INF/"):
        return False
    return name.upper().endswith((".SF", ".RSA", ".DSA", ".EC"))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--official", required=True)
    ap.add_argument("--manifest", required=True)
    ap.add_argument("--classes2", required=True)
    ap.add_argument("--so", required=True)
    ap.add_argument("--libcpp", required=True)
    ap.add_argument("--crt", required=True)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    got = md5(args.official)
    if got != OFFICIAL_MD5:
        sys.exit("官方底包 md5 不符: %s != %s" % (got, OFFICIAL_MD5))

    extras = {
        "classes2.dex": open(args.classes2, "rb").read(),
        "lib/arm64-v8a/libstarry_magic.so": open(args.so, "rb").read(),
        "lib/arm64-v8a/libc++_shared.so": open(args.libcpp, "rb").read(),
        "assets/certs/starlight.crt": open(args.crt, "rb").read(),
    }
    manifest = open(args.manifest, "rb").read()

    zin = zipfile.ZipFile(args.official, "r")
    names = set(zin.namelist())
    for e in extras:
        if e in names:
            sys.exit("官方包已存在条目，拒绝覆盖: %s" % e)

    zout = zipfile.ZipFile(args.out, "w", zipfile.ZIP_DEFLATED, allowZip64=True)
    kept = 0
    for info in zin.infolist():
        n = info.filename
        if is_signature(n) or n in extras:
            continue
        ni = copy.copy(info)
        if n == "AndroidManifest.xml":
            ni.compress_type = zipfile.ZIP_DEFLATED
            zout.writestr(ni, manifest)
            kept += 1
            continue
        ni.compress_type = info.compress_type
        with zin.open(info, "r") as fsrc, zout.open(ni, "w") as fdst:
            shutil.copyfileobj(fsrc, fdst, 1024 * 1024)
        kept += 1

    for n, data in extras.items():
        ni = zipfile.ZipInfo(n, date_time=(1981, 1, 1, 1, 1, 1))
        ni.compress_type = zipfile.ZIP_DEFLATED
        ni.external_attr = 0o644 << 16
        ni.create_system = 3
        zout.writestr(ni, data)
        kept += 1
    zout.close()
    zin.close()

    # 闭环：官方非签名条目一个不少；关键文件逐字节不变。
    a = zipfile.ZipFile(args.official, "r")
    b = zipfile.ZipFile(args.out, "r")
    an = {i.filename: i for i in a.infolist()}
    bn = {i.filename: i for i in b.infolist()}
    missing = [n for n in an if not is_signature(n) and n not in bn]
    if missing:
        sys.exit("官方条目丢失: %s" % missing[:5])
    changed = []
    for n, i in an.items():
        if is_signature(n) or n == "AndroidManifest.xml":
            continue
        j = bn[n]
        if (i.CRC, i.file_size, i.compress_type) != (j.CRC, j.file_size, j.compress_type):
            changed.append(n)
    if changed:
        sys.exit("官方条目被改动: %s" % changed[:5])
    for n in KEY_FILES:
        ha = hashlib.sha256(a.read(n)).hexdigest()
        hb = hashlib.sha256(b.read(n)).hexdigest()
        if ha != hb:
            sys.exit("关键文件变化: %s" % n)
    a.close()
    b.close()

    print("inject ok: entries=%d out=%s size=%d" % (kept, args.out, os.path.getsize(args.out)))


if __name__ == "__main__":
    main()
