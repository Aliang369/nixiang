#!/usr/bin/env python3
"""境界刀鸣私服 1.27.174003 外科组装：保留官方字节，只替换 Manifest、NOP hhld(arm64+x86_64)、新增引导/Guard 资产。"""
import argparse
import zipfile
import shutil
from pathlib import Path

zipfile.ZIP64_LIMIT = 0xFFFFFFFF

HH = {
    "lib/arm64-v8a/libhhld-rt.so": (0x5C270, b"\x1f\x20\x03\xd5", b"\x1f\x20\x03\xd5"),  # 已是 NOP，校验原字节
    "lib/x86_64/libhhld-rt.so": (0x5F99D, b"\xff\x53\x08", b"\x0f\x1f\x00"),
}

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
    ap.add_argument("--bootstrap", required=True)
    ap.add_argument("--guard-so", required=True)
    ap.add_argument("--guard-so-x86", required=True)
    ap.add_argument("--pin", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    repl = {"AndroidManifest.xml": open(a.manifest, "rb").read()}
    new_entries = [
        ("classes17.dex", open(a.bootstrap, "rb").read(), zipfile.ZIP_DEFLATED),
        ("lib/arm64-v8a/libstarryguard.so", open(a.guard_so, "rb").read(), zipfile.ZIP_STORED),
        ("lib/x86_64/libstarryguard.so", open(a.guard_so_x86, "rb").read(), zipfile.ZIP_STORED),
        ("assets/starry_guard_pin.json", open(a.pin, "rb").read(), zipfile.ZIP_DEFLATED),
    ]
    with zipfile.ZipFile(a.base, "r") as zin, zipfile.ZipFile(a.out, "w", allowZip64=True) as zout:
        names = set(zin.namelist())
        for name, _, _ in new_entries:
            if name in names: raise SystemExit("ERROR: entry already exists in base: " + name)
        for k in HH:
            if k not in names: raise SystemExit("ERROR: missing hhld entry: " + k)
        n_hh = 0
        seen = set()
        for info in zin.infolist():
            name = info.filename
            if name.startswith("META-INF/"):
                continue
            if name == "AndroidManifest.xml":
                write_bytes(zout, name, repl[name])
                seen.add(name)
            elif name in HH:
                off, old, new = HH[name]
                data = zin.read(info)
                if data[off:off + len(old)] != old:
                    raise SystemExit("hhld patch miss %s @ %#x: %s" % (name, off, data[off:off + len(old)].hex()))
                if old != new:
                    data = data[:off] + new + data[off + len(new):]
                info2 = zipfile.ZipInfo(name, date_time=info.date_time)
                info2.compress_type = info.compress_type
                info2.external_attr = info.external_attr
                info2.create_system = 3
                zout.writestr(info2, data)
                seen.add(name)
                n_hh += 1
            else:
                copy_entry(zin, zout, info)
                seen.add(name)
        if n_hh != len(HH):
            raise SystemExit("hhld NOP miss count: %d" % n_hh)
        for name, data, ctype in new_entries:
            if name in seen:
                raise SystemExit("ERROR: duplicate new entry: " + name)
            write_bytes(zout, name, data, ctype)
            seen.add(name)
    print("merged entries=%d replaced=2 added=4 hhld_nop=%d" % (len(seen), n_hh))

if __name__ == "__main__":
    main()
