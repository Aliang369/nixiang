#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""现代战舰 0.112.0.120516670 — 外科合并：官方底包 + 私有 Manifest + classes5 + Guard v2（官方 dex/so/metadata 全部原样）。"""
import argparse, re, shutil, zipfile
zipfile.ZIP64_LIMIT = 0xFFFFFFFF
SIG_RE = re.compile(r'^META-INF/(?:MANIFEST\.MF|.*\.(?:SF|RSA|DSA|EC))$', re.I)


def copy_entry(zin, zout, info):
    new_info = zipfile.ZipInfo(info.filename, date_time=info.date_time)
    new_info.compress_type = zipfile.ZIP_STORED if info.filename == 'resources.arsc' else info.compress_type
    new_info.external_attr = info.external_attr
    new_info.create_system = info.create_system
    new_info.internal_attr = info.internal_attr
    with zin.open(info, 'r') as src, zout.open(new_info, 'w') as dst:
        shutil.copyfileobj(src, dst, 1 << 20)


def write_bytes(zout, name, data):
    zi = zipfile.ZipInfo(name)
    zi.compress_type = zipfile.ZIP_DEFLATED
    zi.external_attr = 0o100644 << 16
    zout.writestr(zi, data)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--base', required=True)
    ap.add_argument('--manifest', required=True)
    ap.add_argument('--classes5', required=True)
    ap.add_argument('--killer', required=True)
    ap.add_argument('--guard-so', required=True)
    ap.add_argument('--pin', required=True)
    ap.add_argument('--out', required=True)
    a = ap.parse_args()
    manifest_bytes = open(a.manifest, 'rb').read()
    with zipfile.ZipFile(a.base, 'r') as _z:
        used = set()
        for n in _z.namelist():
            m = re.fullmatch(r'classes(\d*)\.dex', n)
            if m:
                used.add(int(m.group(1)) if m.group(1) else 1)
    first = 1
    while first in used or (first + 1) in used:
        first += 1
    def dex_name(i):
        return 'classes.dex' if i == 1 else 'classes%d.dex' % i
    boot_name, killer_name = dex_name(first), dex_name(first + 1)
    new_entries = [
        (boot_name, open(a.classes5, 'rb').read()),
        (killer_name, open(a.killer, 'rb').read()),
        ('lib/arm64-v8a/libstarryguard.so', open(a.guard_so, 'rb').read()),
        ('assets/starry_guard_pin.json', open(a.pin, 'rb').read()),
    ]
    print('boot=%s killer=%s' % (boot_name, killer_name))
    seen = set()
    with zipfile.ZipFile(a.base, 'r') as zin, zipfile.ZipFile(a.out, 'w', allowZip64=True) as zout:
        for info in zin.infolist():
            name = info.filename
            if SIG_RE.match(name):
                continue
            if name == 'AndroidManifest.xml':
                write_bytes(zout, name, manifest_bytes)
                seen.add(name)
            else:
                copy_entry(zin, zout, info)
                seen.add(name)
        for name, data in new_entries:
            if name in seen:
                raise SystemExit('new entry already exists in base: ' + name)
            write_bytes(zout, name, data)
            seen.add(name)
    print('merged entries=%d' % len(seen))


if __name__ == '__main__':
    main()
