#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""绿梦：时空之声 1.2.4 / vc13066 TapTap 登录静态改包（新 mod-menu 私有构建输入，不改官方底包）。

改 classes2.dex（TapSDK 位于此 dex）：
  P1 GatekeeperRepository.showErrorToast -> return-void
  P2 GatekeeperRepository.isGatekeeperLoadedSuccessfully()Z -> true
  P3 TapSignKit.getSign(Context)String -> 官方证书 DER MD5 dbcb6bbc8cfbef125cb598fb862e207a
  P4 ClientLoginHandler.canHandle -> false（让 LoginActivityImpl 落到 WebHandler）
  P5 CloudLoginHandler.canHandle -> false

用法: python 04_scripts/绿梦/patch_lmskzs_dex.py [--apk <官方底包>] [--out-dir <输出目录>]
输出: <out-dir>/out_classes2.dex
"""
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_APK = ROOT / "02_apks" / "绿梦" / "绿梦_1.2.4_taptap_official.apk"
DEFAULT_OUT = ROOT / "mod-menu" / "mod-menu-games" / "lmskzs" / "build" / "patched"
BASE_SHA256 = "76c4dcbe7b597822f4310070bee25d75f088df6a503613788e514730b14f56eb"
ORIG_DEX2_SHA256 = "1a1d5bcc0129370bdd2c80fb20e784ea65c223d6343730482802eee350f1119a"
CERT_MD5 = "dbcb6bbc8cfbef125cb598fb862e207a"
BAKSMALI = ROOT / "01_tools" / "smali" / "baksmali-fat.jar"
SMALI = ROOT / "01_tools" / "smali" / "smali-fat.jar"


def die(msg):
    print("ERROR: " + msg, file=sys.stderr)
    raise SystemExit(1)


def sha256_file(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def java_bin():
    cands = []
    for key in ("NIXIANG_JAVA17", "JAVA_HOME"):
        v = os.environ.get(key)
        if v:
            cands += [Path(v) / "bin" / "java.exe", Path(v) / "bin" / "java"]
    for c in cands:
        if c.is_file(): return str(c)
    j = shutil.which("java")
    if j: return j
    die("找不到 Java 17（NIXIANG_JAVA17 / JAVA_HOME / PATH）")


def run(cmd, label):
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        if r.stdout: print(r.stdout[-2000:])
        if r.stderr: print(r.stderr[-2000:], file=sys.stderr)
        die("%s 失败（rc=%d）" % (label, r.returncode))
    return r.stdout


def replace_method(text, header, body, label):
    pat = re.compile(r"\.method " + re.escape(header) + r"\n.*?\.end method", re.S)
    hits = list(pat.finditer(text))
    if len(hits) != 1:
        die("%s 锚点命中 %d 处（期望 1）：%s" % (label, len(hits), header))
    block = ".method " + header + "\n" + body + ".end method"
    return pat.sub(lambda _m: block, text, count=1)


def edit_smali(dec, rel, fn):
    p = dec / rel
    if not p.is_file(): die("缺 smali: %s" % rel)
    p.write_text(fn(p.read_text(encoding="utf-8")), encoding="utf-8")


def main():
    ap = argparse.ArgumentParser(description="绿梦 1.2.4 TapTap 登录 dex 补丁（私有构建输入）")
    ap.add_argument("--apk", default=str(DEFAULT_APK))
    ap.add_argument("--out-dir", default=str(DEFAULT_OUT))
    ap.add_argument("--keep-work", action="store_true", help="保留 _work_dex 供比对")
    args = ap.parse_args()
    apk = Path(args.apk).resolve()
    out = Path(args.out_dir).resolve()
    if not apk.is_file(): die("底包不存在: %s" % apk)
    for p in (BAKSMALI, SMALI):
        if not p.is_file(): die("缺 smali 工具: %s" % p)
    java = java_bin()
    got_base = sha256_file(apk)
    if got_base != BASE_SHA256:
        die("底包 sha256 不符（期望 %s，实得 %s）" % (BASE_SHA256, got_base))
    work = out / "_work_dex"
    if work.exists(): shutil.rmtree(work)
    work.mkdir(parents=True)
    print("[0] 1.2.4 官方底包 %d B sha256=%s" % (apk.stat().st_size, got_base))
    with zipfile.ZipFile(apk) as z:
        raw = z.read("classes2.dex")
    src = work / "classes2.dex"
    src.write_bytes(raw)
    got_orig = hashlib.sha256(raw).hexdigest()
    if got_orig != ORIG_DEX2_SHA256:
        die("classes2.dex 原始 sha256 不符（期望 %s，实得 %s）" % (ORIG_DEX2_SHA256, got_orig))
    dec = work / "dec2"
    print("[1] baksmali classes2.dex -> %s" % dec)
    run([java, "-Xmx2g", "-jar", str(BAKSMALI), "d", str(src), "-o", str(dec), "--jobs", "6"], "baksmali classes2.dex")
    classes_before = sorted(run([java, "-Xmx2g", "-jar", str(BAKSMALI), "list", "classes", str(src)], "list original classes").splitlines())

    def p1(text):
        return replace_method(text, "private final showErrorToast(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;)V",
                              "    .registers 8\n\n    return-void\n", "P1 GatekeeperRepository.showErrorToast")
    def p2(text):
        return replace_method(text, "public final isGatekeeperLoadedSuccessfully()Z",
                              "    .registers 2\n\n    const/4 v0, 0x1\n\n    return v0\n", "P2 GatekeeperRepository.isGatekeeperLoadedSuccessfully")
    def p3(text):
        body = "    .registers 4\n\n    const-string v0, \"%s\"\n\n    return-object v0\n" % CERT_MD5
        return replace_method(text, "public final getSign(Landroid/content/Context;)Ljava/lang/String;", body, "P3 TapSignKit.getSign")
    def nohandle(label):
        def f(text):
            return replace_method(text, "public canHandle(Landroid/app/Activity;Lcom/taptap/sdk/login/internal/bean/LoginRequest;)Z",
                                  "    .registers 4\n\n    const/4 v0, 0x0\n\n    return v0\n", label)
        return f

    edit_smali(dec, "com/taptap/sdk/initializer/repository/GatekeeperRepository.smali", lambda t: p2(p1(t)))
    edit_smali(dec, "com/taptap/sdk/kit/internal/utils/TapSignKit.smali", p3)
    edit_smali(dec, "com/taptap/sdk/login/internal/handlers/client/ClientLoginHandler.smali", nohandle("P4 ClientLoginHandler.canHandle"))
    edit_smali(dec, "com/taptap/sdk/login/internal/handlers/cloud/CloudLoginHandler.smali", nohandle("P5 CloudLoginHandler.canHandle"))
    print("    patched P1 + P2 + P3 + P4 + P5")
    dest = out / "out_classes2.dex"
    print("[2] smali assemble -a 24 -> %s" % dest)
    run([java, "-Xmx2g", "-jar", str(SMALI), "assemble", "-a", "24", str(dec), "-o", str(dest)], "smali assemble classes2.dex")
    got_out = sha256_file(dest)
    head = dest.read_bytes()[:8]
    if not (head.startswith(b"dex\n") and head.endswith(b"\x00")):
        die("out_classes2.dex DEX 头异常: %r" % head)
    raw_out = dest.read_bytes()
    for token in (b"TapSignKit", b"GatekeeperRepository", CERT_MD5.encode()):
        if token not in raw_out: die("out_classes2.dex 缺标记: %r" % token)
    classes_after = sorted(run([java, "-Xmx2g", "-jar", str(BAKSMALI), "list", "classes", str(dest)], "list patched classes").splitlines())
    if classes_before != classes_after: die("classes2.dex 改前后类集合不一致")
    print("[3] OK out_classes2.dex %d B sha256=%s class_set_same=%d" % (dest.stat().st_size, got_out, len(classes_after)))
    if not args.keep_work:
        shutil.rmtree(work)
    print("DONE: %s" % out)


if __name__ == "__main__":
    main()
