#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""弓箭传说2 1.2.0 — TapTap 改包法：TapSignKit.getSign 静态回灌官方证书 MD5。

官方证书（Habby）DER MD5 = b298339c438d6645a4b649b984360c26（由 apksigner 实测）。
只改 base APK 内命中 TapSignKit 的 notebooks dex，其余 dex 字节不变。
用法：python gjc2_patch_tapsdk_dex.py [--apk ...] [--out .../classes3.dex] [--work ...]
"""
import argparse, hashlib, os, re, shutil, subprocess, sys, zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SMALI_DIR = REPO / "01_tools" / "smali"
MD5 = "b298339c438d6645a4b649b984360c26"
CLS = "com/taptap/sdk/kit/internal/utils/TapSignKit.smali"
OLD_SIG = ".method public final getSign(Landroid/content/Context;)Ljava/lang/String;"
NEW_BODY = (
    OLD_SIG + "\n"
    "    .registers 2\n\n"
    "    const-string v0, \"" + MD5 + "\"\n\n"
    "    return-object v0\n"
    ".end method\n"
)

def die(msg):
    print("ERROR: " + msg, file=sys.stderr); sys.exit(1)

def java_bin():
    cands = []
    if os.environ.get("NIXIANG_JAVA17"):
        cands += [Path(os.environ["NIXIANG_JAVA17"]) / "bin" / "java.exe",
                  Path(os.environ["NIXIANG_JAVA17"]) / "bin" / "java"]
    la = os.environ.get("LOCALAPPDATA")
    if la:
        cands.append(Path(la) / "Programs" / "Microsoft" / "jdk-17.0.20.101-hotspot" / "bin" / "java.exe")
    cands.append(Path("C:/Program Files/Microsoft/jdk-17.0.20.101-hotspot/bin/java.exe"))
    for c in cands:
        if c.is_file(): return str(c)
    return "java"

def run(cmd, **kw):
    r = subprocess.run(cmd, **kw)
    if r.returncode != 0: die("command failed (%d): %s" % (r.returncode, " ".join(map(str, cmd))))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--apk", default=str(REPO / "02_apks" / "弓箭传说2" / "弓箭传说2_1.2.0_taptap_official_from_device.apk"))
    ap.add_argument("--out", default=str(REPO / "07_patched" / "弓箭传说2" / "surgical" / "classes3.dex"))
    ap.add_argument("--work", default=str(REPO / "13_scratch" / "gjc2_build" / "tapdex"))
    ap.add_argument("--keep-work", action="store_true")
    a = ap.parse_args()
    work = Path(a.work)
    if work.exists(): shutil.rmtree(work)
    work.mkdir(parents=True)
    hit = []
    with zipfile.ZipFile(a.apk) as z:
        for n in z.namelist():
            if re.fullmatch(r"classes\d*\.dex", n):
                data = z.read(n)
                if b"Lcom/taptap/sdk/kit/internal/utils/TapSignKit;" in data:
                    hit.append((n, data))
    if len(hit) != 1:
        die("expected exactly one dex with TapSignKit, got %r" % [x[0] for x in hit])
    dex_name, dex_data = hit[0]
    src_dex = work / dex_name
    src_dex.write_bytes(dex_data)
    java = java_bin()
    if not (SMALI_DIR / "baksmali-fat.jar").is_file() or not (SMALI_DIR / "smali-fat.jar").is_file():
        die("missing smali fat jars in %s" % SMALI_DIR)
    outdir = work / "smali"
    run([java, "-jar", str(SMALI_DIR / "baksmali-fat.jar"), "d", str(src_dex), "-o", str(outdir)])
    smali = outdir / CLS
    if not smali.is_file():
        die("TapSignKit.smali missing after baksmali")
    t = smali.read_text(encoding="utf-8")
    pat = re.compile(r"\.method public final getSign\(Landroid/content/Context;\)Ljava/lang/String;\n.*?\n\.end method\n", re.S)
    m = pat.search(t)
    if not m:
        die("getSign anchor not found")
    t = t[:m.start()] + NEW_BODY + t[m.end():]
    smali.write_text(t, encoding="utf-8")
    new_dex = work / ("patched_" + dex_name)
    run([java, "-jar", str(SMALI_DIR / "smali-fat.jar"), "assemble", "-o", str(new_dex), str(outdir)])
    b = new_dex.read_bytes()
    if MD5.encode() not in b:
        die("patched dex does not contain official MD5")
    if b"com/taptap/sdk/kit/internal/utils/TapSignKit" not in b:
        die("patched dex lost TapSignKit")
    out = Path(a.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(b)
    print("[tapdex] source_dex=%s patched=%s size=%d md5=%s sha256=%s" % (
        dex_name, out, len(b), hashlib.md5(b).hexdigest(), hashlib.sha256(b).hexdigest()))
    if not a.keep_work:
        shutil.rmtree(work)

if __name__ == "__main__":
    main()
