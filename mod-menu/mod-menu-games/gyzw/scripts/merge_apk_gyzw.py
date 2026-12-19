#!/usr/bin/env python3
"""按条目流式复制底包，替换 Manifest/classes3/classes4，新增 classes5 + libstarryguard.so。"""
import argparse, re, shutil, sys, zipfile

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

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--manifest", required=True)
    ap.add_argument("--classes3", required=True)
    ap.add_argument("--classes4", required=True)
    ap.add_argument("--classes5", required=True)
    ap.add_argument("--guard-so", required=True)
    ap.add_argument("--pin", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    repl = {
        "AndroidManifest.xml": open(a.manifest, "rb").read(),
        "classes3.dex": open(a.classes3, "rb").read(),
        "classes4.dex": open(a.classes4, "rb").read(),
    }
    new_entries = [
        ("classes5.dex", open(a.classes5, "rb").read()),
        ("lib/arm64-v8a/libstarryguard.so", open(a.guard_so, "rb").read()),
        ("assets/starry_guard_pin.json", open(a.pin, "rb").read()),
    ]
    seen = set()
    with zipfile.ZipFile(a.base, "r") as zin, zipfile.ZipFile(a.out, "w", allowZip64=True) as zout:
        for info in zin.infolist():
            name = info.filename
            if SIG_RE.match(name):
                continue
            if name in repl:
                data = repl[name]
                if name == "resources.arsc":
                    write_bytes(zout, name, data, zipfile.ZIP_STORED)
                else:
                    write_bytes(zout, name, data)
                seen.add(name)
            else:
                copy_entry(zin, zout, info)
                seen.add(name)
        for name, data in new_entries:
            if name in seen:
                raise SystemExit("ERROR: entry already exists in base: " + name)
            write_bytes(zout, name, data)
            seen.add(name)
    print("merged entries=%d" % len(seen))

if __name__ == "__main__":
    main()
