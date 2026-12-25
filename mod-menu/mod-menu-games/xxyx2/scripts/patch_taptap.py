#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""消消英雄2 1.2.29 私有 TapTap 兼容补丁：TapSignKit.getSign 回灌官方证书 MD5；ClientLoginUtils.isClientLogin 恒 false。"""
import argparse, os, re, shutil, subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
BAKSMALI = ROOT / "01_tools" / "smali" / "baksmali-fat.jar"
SMALI = ROOT / "01_tools" / "smali" / "smali-fat.jar"
OFFICIAL_MD5 = "55d94651f0dc17f082a530f98582d78e"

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
        p = sm / "com/taptap/sdk/kit/internal/utils/TapSignKit.smali"
        if not p.is_file(): raise SystemExit("TapSignKit.smali not found")
        t = p.read_text(encoding="utf-8")
        pat = re.compile(r"(\.method public final getSign\(Landroid/content/Context;\)Ljava/lang/String;\n).*?(\.end method)", re.S)
        body = '    .registers 2\n\n    const-string v0, "' + OFFICIAL_MD5 + '"\n\n    return-object v0\n'
        t2, n = pat.subn(lambda m: m.group(1) + body + m.group(2), t)
        if n != 1: raise SystemExit("TapSignKit.getSign replacement count=%d" % n)
        p.write_text(t2, encoding="utf-8")
        p = sm / "com/taptap/sdk/login/impl/utils/ClientLoginUtils.smali"
        if not p.is_file(): raise SystemExit("ClientLoginUtils.smali not found")
        t = p.read_text(encoding="utf-8")
        pat = re.compile(r"(\.method public final isClientLogin\(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;\)Z\n).*?(\.end method)", re.S)
        body = "    .registers 3\n\n    const/4 v0, 0x0\n\n    return v0\n"
        t2, n = pat.subn(lambda m: m.group(1) + body + m.group(2), t)
        if n != 1: raise SystemExit("ClientLoginUtils.isClientLogin replacement count=%d" % n)
        p.write_text(t2, encoding="utf-8")
        run([java_bin(), "-Xmx4g", "-jar", SMALI, "assemble", "-a", "24", sm, "-o", out])
        data = out.read_bytes()
        if OFFICIAL_MD5.encode() not in data: raise SystemExit("patched dex missing official MD5")
        if b"getSign" not in data or b"isClientLogin" not in data: raise SystemExit("patched dex missing method name")
        print("[taptap] OK", out, len(data), "official_md5=" + OFFICIAL_MD5)
    finally:
        shutil.rmtree(work, ignore_errors=True)

if __name__ == "__main__":
    main()
