#!/usr/bin/env python3
"""Extract the release menu dex and add the current-source freshness stamp."""

from __future__ import annotations

import argparse
import hashlib
import shutil
import subprocess
import zipfile
from pathlib import Path


def run(cmd: list[str], label: str) -> None:
    p = subprocess.run(cmd, text=True, capture_output=True)
    if p.returncode != 0:
        print(p.stdout[-4000:])
        print(p.stderr[-4000:])
        raise SystemExit(f"{label} 失败")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--menu-apk", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--stamp", required=True)
    ap.add_argument("--java", required=True)
    ap.add_argument("--smali-jar", required=True)
    ap.add_argument("--baksmali-jar", required=True)
    args = ap.parse_args()

    menu_apk = Path(args.menu_apk).resolve()
    out = Path(args.out).resolve()
    work = Path(args.work).resolve()
    stamp = args.stamp.strip()
    if not stamp.startswith("starry-menu:"):
        raise SystemExit("stamp 必须以 starry-menu: 开头")

    with zipfile.ZipFile(menu_apk) as z:
        dexes = sorted(n for n in z.namelist() if n.startswith("classes") and n.endswith(".dex"))
        if dexes != ["classes.dex"]:
            raise SystemExit(f"菜单 APK 期望单 dex，实得: {dexes}")
        dex_bytes = z.read("classes.dex")

    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    source_dex = work / "source.dex"
    source_dex.write_bytes(dex_bytes)
    smali_dir = work / "smali"
    run(
        [
            args.java,
            "-jar",
            args.baksmali_jar,
            "disassemble",
            "-o",
            str(smali_dir),
            str(source_dex),
        ],
        "baksmali menu",
    )

    stamp_file = smali_dir / "com/starry/magic/TltdkBuildStamp.smali"
    stamp_file.parent.mkdir(parents=True, exist_ok=True)
    stamp_file.write_text(
        f"""\
.class public final Lcom/starry/magic/TltdkBuildStamp;
.super Ljava/lang/Object;
.source "TltdkBuildStamp.java"

.field public static final STAMP:Ljava/lang/String; = "{stamp}"
""",
        encoding="utf-8",
    )
    out.parent.mkdir(parents=True, exist_ok=True)
    run(
        [args.java, "-jar", args.smali_jar, "assemble", "-o", str(out), str(smali_dir)],
        "smali menu",
    )

    data = out.read_bytes()
    for needle in (
        b"com/starry/magic/StarryInitProvider",
        b"com/starry/magic/menu/MenuService",
        b"com/starry/magic/core/GameHooks",
        stamp.encode("ascii"),
    ):
        if needle not in data:
            raise SystemExit(f"菜单 dex 缺必要串: {needle!r}")
    if b"SignSpoof" in data:
        raise SystemExit("菜单 dex 含已删除的 SignSpoof")

    print(f"menu dex {len(data)} B sha256={hashlib.sha256(data).hexdigest()} stamp={stamp}")


if __name__ == "__main__":
    main()
