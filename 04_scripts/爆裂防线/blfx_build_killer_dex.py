#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
爆裂防线 — 生成 MT 形态签名杀手 dex（bin.mt.signature.KillerApplication193）

背景（2026-11-02 实测）：本作 TapSDK 的「包名、签名错误」判定在 **native 层**读取
签名，Java 侧改包（门闩/登录）拦不住；框架的 `StarryAppComponentFactory` 会在
冷启动时 `Class.forName("bin.mt.signature.KillerApplication193", true, cl)`，
killer 的 `<clinit>` 做两件事：
    killPM(pkg, sigB64)  → 替换 PackageInfo.CREATOR + 清 Parcel/PM 反射缓存
                          （只对 pkg 这个包名生效，其余包原样返回）
    killOpen(pkg, p1,p2) → base.apk 读取重定向（本作不启用，参数留空）

模板两形态都支持：
  ① 文本 smali（默认，可入库、可复现）：04_scripts/爆裂防线/assets/blfx_killer_smali
     占位符 @@CERT_B64_WRAPPED@@ / "@@PKG@@"，父类已是 Landroid/app/Application;
  ② 已烘焙 dex（--template <file>.dex，历史形态，需 baksmali 反编译再改常量）

证书来源：底包 META-INF/*.RSA（v1）优先；现代包只有 APK Signing Block v2/v3 时
直接从签名块里取第一张 X.509 证书 DER。

用法：
  python3 04_scripts/爆裂防线/blfx_build_killer_dex.py \
      [--apk <底包>] [--pkg com.muyegame.blfx] \
      [--template <dex|smali_dir>] \
      [--out 07_patched/爆裂防线/surgical/classes4.dex]
"""
import argparse
import base64
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SMALI_DIR = REPO / "01_tools" / "smali"
KILLER_CLS = "mt/signature/KillerApplication193.smali"
KILLER_CLS_ALT = "bin/mt/signature/KillerApplication193.smali"


def die(msg):
    print("ERROR: " + msg, file=sys.stderr)
    sys.exit(1)


def java_bin():
    cands = []
    if os.environ.get("NIXIANG_JAVA17"):
        cands.append(Path(os.environ["NIXIANG_JAVA17"]) / "bin" / "java.exe")
        cands.append(Path(os.environ["NIXIANG_JAVA17"]) / "bin" / "java")
    la = os.environ.get("LOCALAPPDATA")
    if la:
        cands.append(Path(la) / "Programs" / "Microsoft" / "jdk-17.0.20.101-hotspot" / "bin" / "java.exe")
    cands.append(Path("C:/Program Files/Microsoft/jdk-17.0.20.101-hotspot/bin/java.exe"))
    for c in cands:
        if c.is_file():
            return str(c)
    return "java"


def smali_runner(main_class, fat_jar):
    """优先 *-fat.jar；缺失时回退 classpath（mac 侧无 baksmali-fat.jar）。"""
    java = java_bin()
    if fat_jar.is_file():
        return [java, "-jar", str(fat_jar)]
    jars = [str(p) for p in sorted(SMALI_DIR.glob("*.jar"))]
    if not jars:
        die("01_tools/smali 下无 jar")
    return [java, "-cp", os.pathsep.join(jars), main_class]


def openssl_bin():
    if os.environ.get("OPENSSL") and Path(os.environ["OPENSSL"]).is_file():
        return os.environ["OPENSSL"]
    cands = [
        Path("C:/Program Files/Git/mingw64/bin/openssl.exe"),
        Path("C:/Program Files/Git/usr/bin/openssl.exe"),
        Path("/usr/bin/openssl"),
        Path("/opt/homebrew/bin/openssl"),
    ]
    for c in cands:
        if c.is_file():
            return str(c)
    return "openssl"


def cert_der_from_v1(apk: Path):
    with zipfile.ZipFile(apk) as z:
        cand = [n for n in z.namelist()
                if n.startswith("META-INF/") and n.upper().endswith((".RSA", ".DSA", ".EC"))]
        if not cand:
            return None
        rsa = z.read(sorted(cand)[0])
    ssl = openssl_bin()
    tmp = Path(tempfile.mkdtemp(prefix="blfx_cert1_"))
    try:
        (tmp / "cert.p7").write_bytes(rsa)
        r = subprocess.run([ssl, "pkcs7", "-inform", "DER", "-in", str(tmp / "cert.p7"),
                            "-print_certs", "-out", str(tmp / "cert.pem")],
                           capture_output=True, text=True)
        if r.returncode != 0:
            die("openssl pkcs7 失败: " + (r.stderr or "").strip())
        r = subprocess.run([ssl, "x509", "-in", str(tmp / "cert.pem"), "-outform", "DER"],
                           capture_output=True)
        if r.returncode != 0 or not r.stdout:
            die("openssl x509 失败")
        return r.stdout
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def cert_der_from_signing_block(apk: Path):
    data = apk.read_bytes()
    magic = b"APK Sig Block 42"
    i = data.rfind(magic)
    if i <= 0:
        return None
    size = struct.unpack("<Q", data[i - 8:i])[0]
    block_start = i + 16 - size - 8
    block = data[block_start:i + 16]
    pos, end, pairs = 8, len(block) - 24, {}
    while pos < end:
        plen = struct.unpack("<Q", block[pos:pos + 8])[0]
        pid = struct.unpack("<I", block[pos + 8:pos + 12])[0]
        pairs[pid] = block[pos + 12:pos + 8 + plen]
        pos += 8 + plen

    def lp(buf):
        n = struct.unpack("<I", buf[:4])[0]
        return buf[4:4 + n], buf[4 + n:]

    v2 = pairs.get(0x7109871A) or pairs.get(0xF05368C0)
    if not v2:
        return None
    signers, _ = lp(v2)
    signer, _ = lp(signers)
    signed_data, _ = lp(signer)
    _, rest = lp(signed_data)
    certs, _ = lp(rest)
    der, _ = lp(certs)
    return der


def cert_b64(apk: Path) -> str:
    der = cert_der_from_v1(apk) or cert_der_from_signing_block(apk)
    if not der:
        die("底包既无 META-INF/*.RSA 也无 v2/v3 签名块，无法取官方证书")
    sha = hashlib.sha256(der).hexdigest()
    b64 = base64.b64encode(der).decode()
    print("[killer] 官方证书 DER %d B → Base64 %d 字符, SHA-256 %s" % (len(der), len(b64), sha))
    return b64


def bake_from_smali(smali_src: Path, work: Path, sig: str, pkg: str):
    dec = work / "dec"
    dst = dec / "bin"
    if dst.exists():
        shutil.rmtree(dst)
    shutil.copytree(smali_src, dst)
    f = dst / KILLER_CLS
    if not f.is_file():
        die("smali 模板缺 %s" % f)
    t = f.read_text(encoding="utf-8")
    if "@@CERT_B64_WRAPPED@@" not in t:
        die("smali 模板无 @@CERT_B64_WRAPPED@@ 占位符")
    wrapped = "\\n".join(sig[j:j + 64] for j in range(0, len(sig), 64)) + "\\n"
    t = t.replace("@@CERT_B64_WRAPPED@@", wrapped)
    if '"@@PKG@@"' not in t:
        die("smali 模板无 @@PKG@@ 占位符")
    t = t.replace('"@@PKG@@"', '"%s"' % pkg)
    f.write_text(t, encoding="utf-8")
    return dec


def bake_from_dex(tpl: Path, work: Path, baksmali, sig: str, pkg: str):
    dec = work / "dec"
    r = subprocess.run(baksmali + ["d", str(tpl), "-o", str(dec)])
    if r.returncode != 0:
        die("baksmali rc=%d" % r.returncode)
    f = dec / KILLER_CLS_ALT
    if not f.is_file():
        die("dex 模板内无 %s" % KILLER_CLS_ALT)
    t = f.read_text(encoding="utf-8")
    m = re.search(r'const-string v0, "MI[A-Za-z0-9+/=\\n]{40,}"', t)
    if not m:
        die("未定位到签名常量（模板结构变化）")
    t = t[:m.start()] + 'const-string v0, "%s"' % sig + t[m.end():]
    m2 = re.search(r'const-string v1, "[^"]+"', t)
    if not m2:
        die("未定位到包名常量")
    t = t[:m2.start()] + 'const-string v1, "%s"' % pkg + t[m2.end():]
    m3 = re.search(r'^\.super Lcom/mxyzt/gzmy/[^;]+;', t, re.M)
    if m3:
        t = t[:m3.start()] + ".super Landroid/app/Application;" + t[m3.end():]
        t = re.sub(r'invoke-direct \{p0\}, Lcom/mxyzt/gzmy/[^;]+;-><init>\(\)V',
                   'invoke-direct {p0}, Landroid/app/Application;-><init>()V', t)
    if "mxyzt" in t:
        die("父类改写后仍有 mxyzt 残留引用")
    f.write_text(t, encoding="utf-8")
    return dec


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--apk", default=str(REPO / "02_apks/爆裂防线/爆裂防线_1.03.01_original_from_device.apk"))
    ap.add_argument("--pkg", default="com.muyegame.blfx")
    ap.add_argument("--template", default=str(REPO / "04_scripts/爆裂防线/assets/blfx_killer_smali"))
    ap.add_argument("--out", default=str(REPO / "07_patched/爆裂防线/surgical/classes4.dex"))
    a = ap.parse_args()

    apk = Path(a.apk)
    tpl = Path(a.template)
    out = Path(a.out)
    for p in (apk, tpl):
        if not p.exists():
            die("缺文件: %s" % p)

    baksmali = smali_runner("org.jf.baksmali.Main", SMALI_DIR / "baksmali-fat.jar")
    smali = smali_runner("org.jf.smali.Main", SMALI_DIR / "smali-fat.jar")

    sig = cert_b64(apk)

    work = Path(tempfile.mkdtemp(prefix="blfx_killer_dec_"))
    try:
        if tpl.is_dir():
            print("[1/4] 文本 smali 模板 → %s" % tpl)
            dec = bake_from_smali(tpl, work, sig, a.pkg)
        else:
            print("[1/4] baksmali dex 模板 → %s" % tpl)
            dec = bake_from_dex(tpl, work, baksmali, sig, a.pkg)
        print("[2/4] 常量已替换：pkg=%s / 证书 Base64 / super=Application" % a.pkg)

        tmp_dex = work / "killer.dex"
        print("[3/4] smali 汇编")
        r = subprocess.run(smali + ["assemble", str(dec), "-o", str(tmp_dex)])
        if r.returncode != 0:
            die("smali assemble rc=%d" % r.returncode)

        data = tmp_dex.read_bytes()
        assert a.pkg.encode() in data, "产物 dex 缺包名"
        assert sig[:40].encode() in data, "产物 dex 缺签名 Base64 前缀"
        assert b"KillerApplication193" in data, "产物 dex 缺 KillerApplication193"
        assert b"Landroid/app/Application;" in data, "产物 dex 未改父类"
        assert b"mxyzt" not in data, "产物 dex 仍残留原包类引用"
        assert b"@@" not in data, "产物 dex 仍残留 @@ 占位符"
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_bytes(data)
        print("[4/4] %s (%d B, md5 %s)" % (out, len(data), hashlib.md5(data).hexdigest()))
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    main()
