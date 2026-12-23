#!/usr/bin/env python3
"""生存33天 1.0.26 外科装配：保留未改条目，仅替换声明/两个 dex/嵌套插件，并新增 classes18/guard/pin。"""
import argparse
import re
import shutil
import zipfile

SIG_RE = re.compile(r"^META-INF/(?:MANIFEST\.MF|.*\.(?:SF|RSA|DSA|EC))$", re.I)


def copy_entry(zin, zout, info):
    name = info.filename
    ni = zipfile.ZipInfo(name, date_time=info.date_time)
    ni.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else info.compress_type
    ni.external_attr = info.external_attr
    ni.create_system = info.create_system
    ni.internal_attr = info.internal_attr
    with zin.open(info, "r") as src, zout.open(ni, "w") as dst:
        shutil.copyfileobj(src, dst, 1 << 20)


def write_bytes(zout, name, data, compress=zipfile.ZIP_DEFLATED, date_time=(1980, 1, 1, 0, 0, 0)):
    zi = zipfile.ZipInfo(name, date_time=date_time)
    zi.compress_type = compress
    zi.external_attr = 0o100644 << 16
    zout.writestr(zi, data)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--manifest", required=True)
    ap.add_argument("--classes13", required=True)
    ap.add_argument("--classes14", required=True)
    ap.add_argument("--classes18", required=True)
    ap.add_argument("--plugin-name", required=True)
    ap.add_argument("--plugin", required=True)
    ap.add_argument("--guard-so", required=True)
    ap.add_argument("--pin", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    repl = {
        "AndroidManifest.xml": open(a.manifest, "rb").read(),
        "classes13.dex": open(a.classes13, "rb").read(),
        "classes14.dex": open(a.classes14, "rb").read(),
        a.plugin_name: open(a.plugin, "rb").read(),
    }
    new_entries = [
        ("classes18.dex", open(a.classes18, "rb").read()),
        ("lib/arm64-v8a/libstarryguard.so", open(a.guard_so, "rb").read()),
        ("assets/starry_guard_pin.json", open(a.pin, "rb").read()),
    ]
    seen = set()
    replaced = set()
    with zipfile.ZipFile(a.base, "r") as zin, zipfile.ZipFile(a.out, "w", allowZip64=True) as zout:
        for info in zin.infolist():
            name = info.filename
            if SIG_RE.match(name):
                continue
            if name in repl:
                write_bytes(zout, name, repl[name],
                            zipfile.ZIP_STORED if name == "resources.arsc" else info.compress_type,
                            info.date_time)
                seen.add(name)
                replaced.add(name)
            else:
                copy_entry(zin, zout, info)
                seen.add(name)
        for name, data in new_entries:
            if name in seen:
                raise SystemExit("ERROR: entry already exists in base: " + name)
            write_bytes(zout, name, data)
            seen.add(name)
    missing = set(repl) - replaced
    if missing:
        raise SystemExit("ERROR: expected replacement entries missing: " + ", ".join(sorted(missing)))
    print("merged entries=%d replaced=%d added=%d" % (len(seen), len(replaced), len(new_entries)))


if __name__ == "__main__":
    main()
