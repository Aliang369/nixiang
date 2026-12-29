#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""追迹迷城 1.0.20261221 私有 TapTap 兼容补丁：classes4.dex 三处最小静态补丁。"""
import argparse, os, shutil, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
BAKSMALI = ROOT / "01_tools" / "smali" / "baksmali-fat.jar"
SMALI = ROOT / "01_tools" / "smali" / "smali-fat.jar"
PATCH = ROOT / "04_scripts" / "追迹迷城" / "patch_zjmc_tapsdk_static.py"

def java_bin():
    base = os.environ.get("NIXIANG_JAVA17", "")
    if base:
        for name in ("java.exe", "java"):
            p = Path(base) / "bin" / name
            if p.is_file(): return str(p)
    return shutil.which("java") or "java"

def run(cmd):
    print("[taptap]", " ".join(str(x) for x in cmd))
    subprocess.run([str(x) for x in cmd], check=True)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dex", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    src = Path(a.dex); out = Path(a.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    work = out.parent / "taptap_smali_work"
    if work.exists(): shutil.rmtree(work)
    work.mkdir(parents=True)
    try:
        sm = work / "smali"
        run([java_bin(), "-Xmx4g", "-jar", BAKSMALI, "d", src, "-o", sm])
        run([sys.executable, PATCH, sm])
        run([sys.executable, PATCH, "--verify", sm])
        run([java_bin(), "-Xmx4g", "-jar", SMALI, "assemble", "-a", "24", sm, "-o", out])
        data = out.read_bytes()
        if len(data) < 100000: raise SystemExit("patched classes4.dex too small")
        print("[taptap] OK", out, len(data))
    finally:
        shutil.rmtree(work, ignore_errors=True)

if __name__ == "__main__":
    main()
