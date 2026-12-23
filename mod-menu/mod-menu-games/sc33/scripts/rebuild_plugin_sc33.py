#!/usr/bin/env python3
"""Surgically replace classes4.dex in the embedded sq_plugin APK; drop stale v1 signatures."""
import argparse
import re
import shutil
import zipfile

SIG_RE = re.compile(r"^META-INF/(?:MANIFEST\.MF|.*\.(?:SF|RSA|DSA|EC))$", re.I)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--orig", required=True)
    ap.add_argument("--dex", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    dex = open(a.dex, "rb").read()
    seen = False
    with zipfile.ZipFile(a.orig, "r") as zin, zipfile.ZipFile(a.out, "w", allowZip64=True) as zout:
        for info in zin.infolist():
            name = info.filename
            if SIG_RE.match(name):
                continue
            if name == "classes4.dex":
                zi = zipfile.ZipInfo(name, date_time=info.date_time)
                zi.compress_type = zipfile.ZIP_DEFLATED
                zi.external_attr = info.external_attr
                zout.writestr(zi, dex)
                seen = True
                continue
            ni = zipfile.ZipInfo(name, date_time=info.date_time)
            ni.compress_type = info.compress_type
            ni.external_attr = info.external_attr
            ni.create_system = info.create_system
            ni.internal_attr = info.internal_attr
            with zin.open(info, "r") as src, zout.open(ni, "w") as dst:
                shutil.copyfileobj(src, dst, 1 << 20)
    if not seen:
        raise SystemExit("classes4.dex missing in plugin")
    print("rebuilt plugin:", a.out)


if __name__ == "__main__":
    main()
