#!/usr/bin/env python3
"""爆裂防线 blfx 外科 zip 合并：替换 Manifest/classes.dex，最小连续下标新增 bootstrap/killer dex，加 guard so 与 pin。"""
import argparse
import hashlib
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


def write_bytes(zout, name, data, compress):
    zi = zipfile.ZipInfo(name)
    zi.compress_type = compress
    zi.external_attr = 0o100644 << 16
    zout.writestr(zi, data)


def dex_entry_name(idx):
    return "classes.dex" if idx == 1 else "classes%d.dex" % idx


def free_dex_slots(zin):
    used = set()
    for n in zin.namelist():
        m = re.fullmatch(r"classes(\d*)\.dex", n)
        if m:
            used.add(int(m.group(1)) if m.group(1) else 1)
    n = 1
    while n in used:
        n += 1
    if n < 2 or (n + 1) in used:
        raise SystemExit("ERROR: no contiguous pair of free dex slots after classes2: first=%d" % n)
    return dex_entry_name(n), dex_entry_name(n + 1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--manifest", required=True)
    ap.add_argument("--patched-classes", required=True)
    ap.add_argument("--bootstrap", required=True)
    ap.add_argument("--killer", required=True)
    ap.add_argument("--guard-so", required=True)
    ap.add_argument("--pin", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    repl = {
        "AndroidManifest.xml": open(a.manifest, "rb").read(),
        "classes.dex": open(a.patched_classes, "rb").read(),
    }
    with zipfile.ZipFile(a.base, "r") as zin:
        boot_name, killer_name = free_dex_slots(zin)
        new_entries = [
            (boot_name, open(a.bootstrap, "rb").read(), zipfile.ZIP_DEFLATED),
            (killer_name, open(a.killer, "rb").read(), zipfile.ZIP_DEFLATED),
            ("lib/arm64-v8a/libstarryguard.so", open(a.guard_so, "rb").read(), zipfile.ZIP_STORED),
            ("assets/starry_guard_pin.json", open(a.pin, "rb").read(), zipfile.ZIP_DEFLATED),
        ]
        with zipfile.ZipFile(a.out, "w", allowZip64=True) as zout:
            seen = set()
            for info in zin.infolist():
                name = info.filename
                if SIG_RE.match(name):
                    continue
                if name in repl:
                    write_bytes(zout, name, repl[name], zipfile.ZIP_STORED if name == "resources.arsc" else info.compress_type)
                else:
                    copy_entry(zin, zout, info)
                seen.add(name)
            for name, data, comp in new_entries:
                if name in seen:
                    raise SystemExit("ERROR: entry already exists in base: " + name)
                write_bytes(zout, name, data, comp)
                seen.add(name)
    # 自审：未替换原始条目逐字节 sha256 相同
    with zipfile.ZipFile(a.base, "r") as zb, zipfile.ZipFile(a.out, "r") as zf:
        zf_names = set(zf.namelist())
        for n in zb.namelist():
            if SIG_RE.match(n) or n in repl:
                continue
            if n not in zf_names:
                raise SystemExit("ERROR: missing base entry in merged: " + n)
            if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest():
                raise SystemExit("ERROR: untouched base entry changed: " + n)
    print("merged boot=%s killer=%s total_entries=%d" % (boot_name, killer_name, len(seen)))


if __name__ == "__main__":
    main()
