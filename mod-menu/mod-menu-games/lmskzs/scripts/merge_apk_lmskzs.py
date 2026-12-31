#!/usr/bin/env python3
"""绿梦 1.2.4：流式复制官方底包，替换 Manifest 与 classes2.dex，新增 classes4 bootstrap、Guard so、pin 与 fg_orig.apk。"""
import argparse
import re
import shutil
import zipfile

zipfile.ZIP64_LIMIT = 0xFFFFFFFF
SIG_RE = re.compile(r"^META-INF/(?:MANIFEST\.MF|.*\.(?:SF|RSA|DSA|EC))$", re.I)


def copy_entry(zin, zout, info):
    name = info.filename
    new_info = zipfile.ZipInfo(name, date_time=info.date_time)
    new_info.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else info.compress_type
    new_info.external_attr = info.external_attr
    new_info.create_system = info.create_system
    new_info.internal_attr = info.internal_attr
    with zin.open(info, "r") as src, zout.open(new_info, "w") as dst:
        shutil.copyfileobj(src, dst, 1 << 20)


def write_bytes(zout, name, data, compress=zipfile.ZIP_DEFLATED):
    zi = zipfile.ZipInfo(name)
    zi.compress_type = compress
    zi.external_attr = 0o100644 << 16
    zout.writestr(zi, data)


def write_file_stream(zout, name, path, compress=zipfile.ZIP_DEFLATED):
    import os
    zi = zipfile.ZipInfo(name)
    zi.compress_type = compress
    zi.external_attr = 0o100644 << 16
    if compress == zipfile.ZIP_STORED:
        zi.file_size = os.path.getsize(path)
    with open(path, "rb") as src, zout.open(zi, "w") as dst:
        shutil.copyfileobj(src, dst, 1 << 20)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--manifest", required=True)
    ap.add_argument("--dex2", required=True)
    ap.add_argument("--bootstrap", required=True)
    ap.add_argument("--guard-so", required=True)
    ap.add_argument("--pin", required=True)
    ap.add_argument("--fg-orig", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    repl = {
        "AndroidManifest.xml": open(a.manifest, "rb").read(),
        "classes2.dex": open(a.dex2, "rb").read(),
    }
    new_bytes = [
        ("classes4.dex", open(a.bootstrap, "rb").read()),
        ("lib/arm64-v8a/libstarryguard.so", open(a.guard_so, "rb").read()),
        ("assets/starry_guard_pin.json", open(a.pin, "rb").read()),
    ]
    fg_name = "assets/lvmeng/fg_orig.apk"
    new_names = [n for n, _ in new_bytes] + [fg_name]
    seen = set()
    with zipfile.ZipFile(a.base, "r") as zin, zipfile.ZipFile(a.out, "w", allowZip64=True) as zout:
        names = set(zin.namelist())
        for n in list(repl.keys()) + new_names:
            if n not in names and n in repl:
                raise SystemExit("ERROR: replaced entry not in base: " + n)
            if n in names and n in new_names:
                raise SystemExit("ERROR: new entry already exists in base: " + n)
        for info in zin.infolist():
            name = info.filename
            if SIG_RE.match(name):
                continue
            if name in repl:
                write_bytes(zout, name, repl[name])
            else:
                copy_entry(zin, zout, info)
            seen.add(name)
        for name, data in new_bytes:
            if name in seen:
                raise SystemExit("ERROR: duplicate new entry: " + name)
            write_bytes(zout, name, data)
            seen.add(name)
        if fg_name in seen:
            raise SystemExit("ERROR: duplicate new entry: " + fg_name)
        write_file_stream(zout, fg_name, a.fg_orig, zipfile.ZIP_STORED)
        seen.add(fg_name)
    print("merged entries=%d replaced=%d added=%d" % (len(seen), len(repl), len(new_names)))


if __name__ == "__main__":
    main()
