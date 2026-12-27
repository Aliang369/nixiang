#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""魂坠深境 1.2.0 / vc408：TapTap 静态改包法（新 mod-menu 私有工程脚本）。

仅改 classes3.dex（TapSDK 所在）；不写 APK、不改设备。
  classes3.dex  P1 GatekeeperRepository.showErrorToast -> return-void
               P3 TapSignKit.getSign -> 官方证书 DER 的 MD5
               P5 InitializerServiceImpl.checkInitialize(Z)Z -> true
               P2 DefaultTapLoginFragmentProvider.provide 的 aget v2, v3, v2 后插 const/4 v2, 0x3（WebLoginFragment）
               P7 ClientLoginUtils.isClientLogin -> false
               P8 Actions$CN.getAction 的 "com.taptap.sdk.action" -> "com.taptap.sdk.act1on"

用法：
  python mod-menu/mod-menu-games/hzsj/scripts/patch_hzsj_tap_dex.py
输出：<out-dir>/out_classes3.dex；核对原包/原 dex 固定 sha256、类集合与 DEX 头。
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

ROOT = Path(__file__).resolve().parents[4]
DEFAULT_APK = ROOT / "02_apks" / "魂坠深境" / "魂坠深境_1.2.0_taptap_official.apk"
DEFAULT_OUT = ROOT / "mod-menu" / "mod-menu-games" / "hzsj" / "build" / "patched"
BASE_SHA256 = "de4b62c365c7931a928edc4944b6cc7546065751a0925ab6ced988bc04e4ef08"
CLASSES3_SHA256 = "6bd9cbb9e9424b7441980287aa1e5462f6716033990641edec87964101cdb212"
CERT_MD5 = "a3e3c07b81aa322215f6315d7e60b151"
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
    cands += [Path("C:/Program Files/Microsoft/jdk-17.0.20.101-hotspot/bin/java.exe")]
    for c in cands:
        if c.is_file():
            return str(c)
    j = shutil.which("java")
    if j:
        return j
    die("找不到 Java 17（NIXIANG_JAVA17 / JAVA_HOME / PATH）")


def run(cmd, label):
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        if r.stdout:
            print(r.stdout[-2000:])
        if r.stderr:
            print(r.stderr[-2000:], file=sys.stderr)
        die("%s 失败（rc=%d）" % (label, r.returncode))
    return r.stdout


def replace_method(text, header, body, label):
    pat = re.compile(r"\.method " + re.escape(header) + r"\r?\n.*?\r?\n\.end method", re.S)
    hits = list(pat.finditer(text))
    if len(hits) != 1:
        die("%s 锚点命中 %d 处（期望 1）：%s" % (label, len(hits), header))
    block = ".method " + header + "\n" + body + ".end method"
    return pat.sub(lambda _m: block, text, count=1)


def edit_smali(dec, rel, fn):
    p = dec / rel
    if not p.is_file():
        die("缺 smali: %s" % rel)
    p.write_text(fn(p.read_text(encoding="utf-8")), encoding="utf-8", newline="\n")


def patch_classes3(dec):
    def p1(text):
        return replace_method(text,
            "private final showErrorToast(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;)V",
            "    .registers 2\n\n    return-void\n", "P1 GatekeeperRepository.showErrorToast")
    def p3(text):
        body = "    .registers 2\n\n    const-string p0, \"%s\"\n\n    return-object p0\n" % CERT_MD5
        return replace_method(text, "public final getSign(Landroid/content/Context;)Ljava/lang/String;", body, "P3 TapSignKit.getSign")
    def p5(text):
        body = "    .registers 3\n\n    const/4 v0, 0x1\n\n    return v0\n"
        return replace_method(text, "public checkInitialize(Z)Z", body, "P5 InitializerServiceImpl.checkInitialize")
    def p7(text):
        body = "    .registers 5\n\n    const/4 v0, 0x0\n\n    return v0\n"
        return replace_method(text,
            "public final isClientLogin(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;)Z",
            body, "P7 ClientLoginUtils.isClientLogin")
    def p8(text):
        old = 'const-string v0, "com.taptap.sdk.action"'
        if text.count(old) != 1:
            die("P8 Actions$CN action 锚点命中 %d 处（期望 1）" % text.count(old))
        return text.replace(old, 'const-string v0, "com.taptap.sdk.act1on"', 1)

    edit_smali(dec, "com/taptap/sdk/initializer/repository/GatekeeperRepository.smali", p1)
    edit_smali(dec, "com/taptap/sdk/kit/internal/utils/TapSignKit.smali", p3)
    edit_smali(dec, "com/taptap/sdk/initializer/service/InitializerServiceImpl.smali", p5)
    edit_smali(dec, "com/taptap/sdk/login/impl/utils/ClientLoginUtils.smali", p7)
    edit_smali(dec, "com/taptap/sdk/login/impl/data/model/Actions$CN.smali", p8)

    def p2(text):
        header = "public provide(Lcom/taptap/sdk/login/impl/data/model/LoginRequest;)Landroid/app/Fragment;"
        pat = re.compile(r"\.method " + re.escape(header) + r"\r?\n.*?\r?\n\.end method", re.S)
        hits = list(pat.finditer(text))
        if len(hits) != 1:
            die("P2 provide 锚点命中 %d 处（期望 1）" % len(hits))
        block = hits[0].group(0)
        needle = "    aget v2, v3, v2\n"
        if block.count(needle) != 1:
            die("P2 provide 内 aget v2, v3, v2 命中 %d 处（期望 1）" % block.count(needle))
        block2 = block.replace(needle, needle + "\n    const/4 v2, 0x3\n", 1)
        return text[:hits[0].start()] + block2 + text[hits[0].end():]
    edit_smali(dec, "com/taptap/sdk/login/impl/ui/fragment/DefaultTapLoginFragmentProvider.smali", p2)


def main():
    ap = argparse.ArgumentParser(description="魂坠深境 1.2.0 TapTap 登录 dex 补丁（私有构建输入）")
    ap.add_argument("--apk", default=str(DEFAULT_APK))
    ap.add_argument("--out-dir", default=str(DEFAULT_OUT))
    ap.add_argument("--print-dex-sha", action="store_true")
    a = ap.parse_args()
    apk = Path(a.apk)
    out_dir = Path(a.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    work = out_dir / "work"
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)

    if sha256_file(apk) != BASE_SHA256:
        die("底包 sha256 与预期不符: %s" % sha256_file(apk))
    with zipfile.ZipFile(apk) as z:
        raw = z.read("classes3.dex")
    if hashlib.sha256(raw).hexdigest() != CLASSES3_SHA256:
        die("classes3.dex sha256 与预期不符: %s" % hashlib.sha256(raw).hexdigest())
    src_dex = work / "classes3.dex"
    src_dex.write_bytes(raw)
    print("classes3.dex in: sha256=%s md5=%s size=%d" % (hashlib.sha256(raw).hexdigest(), hashlib.md5(raw).hexdigest(), len(raw)))
    if a.print_dex_sha:
        return

    jb = java_bin()
    dec = work / "smali3"
    run([jb, "-jar", str(BAKSMALI), "disassemble", str(src_dex), "-o", str(dec)], "baksmali classes3.dex")
    patch_classes3(dec)
    out_dex = out_dir / "out_classes3.dex"
    if out_dex.exists():
        out_dex.unlink()
    run([jb, "-jar", str(SMALI), "assemble", "-o", str(out_dex), str(dec)], "smali assemble classes3.dex")
    out_raw = out_dex.read_bytes()
    if out_raw[:4] != b"dex\n":
        die("out_classes3.dex DEX 头错误")
    print("out_classes3.dex: sha256=%s md5=%s size=%d" % (hashlib.sha256(out_raw).hexdigest(), hashlib.md5(out_raw).hexdigest(), len(out_raw)))


if __name__ == "__main__":
    main()
