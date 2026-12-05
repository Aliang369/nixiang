#!/usr/bin/env python3
"""Surgically replace the Tltdk login dexes and add Starry menu assets."""

from __future__ import annotations

import argparse
import zipfile
from pathlib import Path


def is_old_signature(name: str) -> bool:
    upper = name.upper()
    return upper.startswith("META-INF/") and (
        upper.endswith(".RSA")
        or upper.endswith(".DSA")
        or upper.endswith(".SF")
        or upper.endswith("MANIFEST.MF")
    )


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--manifest", required=True)
    ap.add_argument("--classes", required=True)
    ap.add_argument("--classes8", required=True)
    ap.add_argument("--menu-dex", required=True)
    ap.add_argument("--so", required=True)
    ap.add_argument("--libcxx", required=True)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    base = Path(args.base).resolve()
    out = Path(args.out).resolve()
    out.parent.mkdir(parents=True, exist_ok=True)

    replacements = {
        "AndroidManifest.xml": Path(args.manifest).read_bytes(),
        "classes.dex": Path(args.classes).read_bytes(),
        "classes8.dex": Path(args.classes8).read_bytes(),
    }
    additions = {
        "classes11.dex": (Path(args.menu_dex).read_bytes(), zipfile.ZIP_DEFLATED),
        "lib/arm64-v8a/libstarry_magic.so": (Path(args.so).read_bytes(), zipfile.ZIP_STORED),
        "lib/arm64-v8a/libc++_shared.so": (Path(args.libcxx).read_bytes(), zipfile.ZIP_STORED),
    }

    if out.exists():
        out.unlink()
    with zipfile.ZipFile(base, "r") as zin, zipfile.ZipFile(out, "w") as zout:
        zout.comment = zin.comment
        seen = set()
        for info in zin.infolist():
            name = info.filename
            seen.add(name)
            if is_old_signature(name):
                continue
            data = replacements.get(name)
            if data is None:
                data = zin.read(name)
            zout.writestr(info, data)

        if "classes11.dex" in seen:
            raise SystemExit("底包已存在 classes11.dex，最小空闲下标断言失败")
        for name, (data, compression) in additions.items():
            info = zipfile.ZipInfo(name, date_time=(1981, 1, 1, 1, 1, 0))
            info.compress_type = compression
            info.external_attr = 0o644 << 16
            zout.writestr(info, data)

    with zipfile.ZipFile(out) as z:
        names = set(z.namelist())
        required = {
            "AndroidManifest.xml",
            "classes.dex",
            "classes8.dex",
            "classes11.dex",
            "lib/arm64-v8a/libstarry_magic.so",
            "lib/arm64-v8a/libc++_shared.so",
        }
        missing = required - names
        if missing:
            raise SystemExit(f"组装 APK 缺条目: {sorted(missing)}")
        if z.read("classes.dex") != replacements["classes.dex"]:
            raise SystemExit("classes.dex 回读不一致")
        if z.read("classes8.dex") != replacements["classes8.dex"]:
            raise SystemExit("classes8.dex 回读不一致")
        if z.read("AndroidManifest.xml") != replacements["AndroidManifest.xml"]:
            raise SystemExit("AndroidManifest.xml 回读不一致")
        if z.read("classes11.dex") != additions["classes11.dex"][0]:
            raise SystemExit("classes11.dex 回读不一致")
        for so_name in ("lib/arm64-v8a/libstarry_magic.so", "lib/arm64-v8a/libc++_shared.so"):
            if z.read(so_name) != additions[so_name][0]:
                raise SystemExit(f"{so_name} 回读不一致")

    print(f"unsigned APK: {out} ({out.stat().st_size} B)")


if __name__ == "__main__":
    main()
