#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""旷野征途 5.6 / vc56：TapTap 静态改包法的两个 dex 补丁（新 mod-menu 私有工程脚本）。

本文件是 5.6 登录补丁的可重放实现（继承 5.2 P1–P6 语义）；不写 APK，不改设备。
  classes.dex  P1 GatekeeperRepository.showErrorToast -> return-void
               P3 TapSignKit.getSign -> 官方证书 DER 的 MD5
               P5 InitializerServiceImpl.checkInitialize(Z)Z -> true
               P6 InitializerServiceImpl.checkLocalInitialize(Z)Z -> true
  classes2.dex P2 DefaultTapLoginFragmentProvider.provide 唯一 aget 后插 const/4 v2, 0x3
               P4 PrivacyActivity.getVerifiedVersionCode -> const-wide/16 v0, 0x34; return-wide v0

P5/P6：5.2/5.6 TapTapLogin.loginWithScopes → TapSdkChecker.checkInitialize → InitializerServiceImpl
只认 TapInitState.Success；Failed 态阻断登录。P1 只掐 showErrorToast，不阻止 Failed 状态写入。

用法：
  python mod-menu/mod-menu-games/kyzt/scripts/patch_kyzt_dex.py
  python mod-menu/mod-menu-games/kyzt/scripts/patch_kyzt_dex.py --apk <5.6官方底包> --out-dir mod-menu/mod-menu-games/kyzt/build/patched
输出：<out-dir>/out_classes.dex、out_classes2.dex；核对原包/原 dex 固定 sha256、类集合与 DEX 头。
注：smali-fat 2.5.2 assemble 对同一输入不保证逐字节确定；新生成的产物应冻结，并把其实际
    sha256 写入 surgical_kyzt_5.2.sh 的 KYZT_CLASSES*_SHA256_EXPECT；不要用旧候选哈希。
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
DEFAULT_APK = ROOT / "02_apks" / "旷野征途" / "旷野征途_5.6_taptap_official.apk"
DEFAULT_OUT = ROOT / "mod-menu" / "mod-menu-games" / "kyzt" / "build" / "patched"
BASE_SHA256 = "2e9949f9c23e7d9c7fda3f5814a4ce837fcc70b67d2bd2f460d6ed4836a40c14"
CERT_MD5 = "360c78f563dd471fa6df02cc68045a31"
BAKSMALI = ROOT / "01_tools" / "smali" / "baksmali-fat.jar"
SMALI = ROOT / "01_tools" / "smali" / "smali-fat.jar"
# 5.6 原 dex 固定 sha256（输入身份钉）；assemble 输出必须结构核验后另行冻结哈希
EXPECTED = {
    "classes.dex": "761a248c8ad96ffa6607f7dd913292052e39e61de40649f4e7ec76bd594144ed",
    "classes2.dex": "62eb3d3f2e07c572fe8513ee2765d003e81d8ec42f0efcc0f921b4497bada75a",
}
TRUE_BODY = "    .registers 5\n\n    const/4 v0, 0x1\n\n    return v0\n"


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


def patch_classes1(dec):
    def p1(text):
        return replace_method(text, "private final showErrorToast(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;)V", "    .registers 5\n\n    return-void\n", "P1 GatekeeperRepository.showErrorToast")
    def p3(text):
        body = "    .registers 5\n\n    const-string v0, \"%s\"\n\n    return-object v0\n" % CERT_MD5
        return replace_method(text, "public final getSign(Landroid/content/Context;)Ljava/lang/String;", body, "P3 TapSignKit.getSign")
    def p5p6(text):
        text = replace_method(text, "public checkInitialize(Z)Z", TRUE_BODY, "P5 InitializerServiceImpl.checkInitialize")
        return replace_method(text, "public checkLocalInitialize(Z)Z", TRUE_BODY, "P6 InitializerServiceImpl.checkLocalInitialize")
    edit_smali(dec, "com/taptap/sdk/initializer/repository/GatekeeperRepository.smali", p1)
    edit_smali(dec, "com/taptap/sdk/kit/internal/utils/TapSignKit.smali", p3)
    edit_smali(dec, "com/taptap/sdk/initializer/service/InitializerServiceImpl.smali", p5p6)


def patch_classes2(dec):
    def p2(text):
        header = "public provide(Lcom/taptap/sdk/login/impl/data/model/LoginRequest;)Landroid/app/Fragment;"
        pat = re.compile(r"\.method " + re.escape(header) + r"\n.*?\.end method", re.S)
        hits = list(pat.finditer(text))
        if len(hits) != 1: die("P2 provide 锚点命中 %d 处（期望 1）" % len(hits))
        block = hits[0].group(0)
        needle = "    aget v2, v3, v2\n"
        if block.count(needle) != 1:
            die("P2 provide 内 aget v2, v3, v2 命中 %d 处（期望 1）" % block.count(needle))
        block2 = block.replace(needle, needle + "\n    const/4 v2, 0x3\n", 1)
        return text[:hits[0].start()] + block2 + text[hits[0].end():]
    def p4(text):
        body = "    .registers 3\n\n    const-wide/16 v0, 0x38\n\n    return-wide v0\n"
        return replace_method(text, "public static getVerifiedVersionCode(Landroid/content/Context;)J", body, "P4 PrivacyActivity.getVerifiedVersionCode")
    edit_smali(dec, "com/taptap/sdk/login/impl/ui/fragment/DefaultTapLoginFragmentProvider.smali", p2)
    edit_smali(dec, "com/xiefeng/game2d/PrivacyActivity.smali", p4)


def main():
    ap = argparse.ArgumentParser(description="旷野征途 5.6 TapTap 登录 dex 补丁（私有构建输入）")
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
    print("[0] 5.6 官方底包 %d B sha256=%s" % (apk.stat().st_size, got_base))
    with zipfile.ZipFile(apk) as z:
        for dex in ("classes.dex", "classes2.dex"):
            raw = z.read(dex)
            src = work / dex
            src.write_bytes(raw)
            want_orig = EXPECTED[dex]
            got_orig = hashlib.sha256(raw).hexdigest()
            if got_orig != want_orig:
                die("%s 原始 sha256 不符（期望 %s，实得 %s）" % (dex, want_orig, got_orig))
            dec = work / ("dec1" if dex == "classes.dex" else "dec2")
            print("[1] baksmali %s -> %s" % (dex, dec))
            run([java, "-jar", str(BAKSMALI), "d", str(src), "-o", str(dec), "--jobs", "6"], "baksmali " + dex)
            classes_before = sorted(run([java, "-jar", str(BAKSMALI), "list", "classes", str(src)], "list original classes").splitlines())
            if dex == "classes.dex":
                patch_classes1(dec)
                out_name = "out_classes.dex"
                print("    patched P1 + P3 + P5 + P6")
            else:
                patch_classes2(dec)
                out_name = "out_classes2.dex"
                print("    patched P2 + P4")
            dest = out / out_name
            print("[2] smali assemble -a 24 -> %s" % dest)
            run([java, "-jar", str(SMALI), "assemble", "-a", "24", str(dec), "-o", str(dest)], "smali assemble " + dex)
            got_out = sha256_file(dest)
            head = dest.read_bytes()[:8]
            if head != b"dex\n037\x00": die("%s DEX 头/版本异常: %r" % (out_name, head))
            classes_after = sorted(run([java, "-jar", str(BAKSMALI), "list", "classes", str(dest)], "list patched classes").splitlines())
            if classes_before != classes_after: die("%s 改前后类集合不一致" % out_name)
            print("[3] OK %s %d B sha256=%s class_set_same=%d" % (out_name, dest.stat().st_size, got_out, len(classes_after)))
    if not args.keep_work:
        shutil.rmtree(work)
    print("DONE: %s" % out)


if __name__ == "__main__":
    main()
