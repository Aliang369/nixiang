#!/usr/bin/env python3
"""山海幻境 4.6 外科组装：保留官方字节，只替换 Manifest/classes.dex/classes4.dex，新增 classes5 与双架构 Guard 资产。"""
import argparse
import zipfile
import shutil

zipfile.ZIP64_LIMIT = 0xFFFFFFFF

SIG_NAMES = {"META-INF/MANIFEST.MF"}
SIG_SUFFIXES = (".SF", ".RSA", ".DSA", ".EC")

def is_signature_entry(name):
    upper = name.upper()
    if upper in SIG_NAMES:
        return True
    if upper.startswith("META-INF/") and "/" not in upper[len("META-INF/"):]:
        return upper.endswith(tuple(s.upper() for s in SIG_SUFFIXES))
    return False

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
    ap.add_argument("--classes", required=True)
    ap.add_argument("--classes4", required=True)
    ap.add_argument("--bootstrap", required=True)
    ap.add_argument("--guard-so", required=True)
    ap.add_argument("--guard-so-x86", required=True)
    ap.add_argument("--pin", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    repl = {
        "AndroidManifest.xml": open(a.manifest, "rb").read(),
        "classes.dex": open(a.classes, "rb").read(),
        "classes4.dex": open(a.classes4, "rb").read(),
    }
    new_entries = [
        ("classes5.dex", open(a.bootstrap, "rb").read(), zipfile.ZIP_DEFLATED),
        ("lib/arm64-v8a/libstarryguard.so", open(a.guard_so, "rb").read(), zipfile.ZIP_STORED),
        ("lib/x86_64/libstarryguard.so", open(a.guard_so_x86, "rb").read(), zipfile.ZIP_STORED),
        ("assets/starry_guard_pin.json", open(a.pin, "rb").read(), zipfile.ZIP_DEFLATED),
    ]
    with zipfile.ZipFile(a.base, "r") as zin, zipfile.ZipFile(a.out, "w", allowZip64=True) as zout:
        names = set(zin.namelist())
        for k in repl:
            if k not in names:
                raise SystemExit("ERROR: missing base entry: " + k)
        for name, _, _ in new_entries:
            if name in names:
                raise SystemExit("ERROR: entry already exists in base: " + name)
        seen = set()
        kept_meta = 0
        skipped_sig = 0
        for info in zin.infolist():
            name = info.filename
            if is_signature_entry(name):
                skipped_sig += 1
                continue
            if name in repl:
                write_bytes(zout, name, repl[name])
                seen.add(name)
            else:
                copy_entry(zin, zout, info)
                seen.add(name)
                if name.startswith("META-INF/"):
                    kept_meta += 1
        for name, data, ctype in new_entries:
            if name in seen:
                raise SystemExit("ERROR: duplicate new entry: " + name)
            write_bytes(zout, name, data, ctype)
            seen.add(name)
    print("merged entries=%d replaced=%d added=%d skipped_signature=%d kept_meta=%d" % (
        len(seen), len(repl), len(new_entries), skipped_sig, kept_meta))

if __name__ == "__main__":
    main()
