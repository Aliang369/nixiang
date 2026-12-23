#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""阿瑞斯病毒 2.0.0 TapSDK 4.10.7 改包法静态补丁。

只改官方 classes3.dex 的四处方法体：
  1. TapSignKit.getSign(Context)String -> 返回官方证书 DER MD5（小写）
  2. ClientLoginUtils.isClientLogin(Activity, Actions)Z -> 恒 false，登录走 WEB
  3. GatekeeperRepository.isGatekeeperLoadedSuccessfully()Z -> 恒 true
  4. GatekeeperRepository.showErrorToast(TapNetworkException)V -> return-void
"""
import argparse, hashlib, os, pathlib, re, shutil, subprocess, sys, zipfile

REPO = pathlib.Path(__file__).resolve().parents[2]
OFFICIAL_CERT_MD5 = "e85e45f3f5c4798963e0cbf66392246f"  # 官方 ZZone 证书 DER 的 MD5（apksigner/openssl 核对）
SMALI_DIR = REPO / "01_tools" / "smali"
BAKSMALI = SMALI_DIR / "baksmali-fat.jar"
SMALI = SMALI_DIR / "smali-fat.jar"

def die(msg):
    print("ERROR: " + msg, file=sys.stderr)
    sys.exit(1)

def java_bin():
    root = os.environ.get("NIXIANG_JAVA17", "")
    cands = []
    if root:
        cands += [pathlib.Path(root) / "bin" / "java.exe", pathlib.Path(root) / "bin" / "java"]
    la = os.environ.get("LOCALAPPDATA")
    if la:
        cands.append(pathlib.Path(la) / "Programs" / "Microsoft" / "jdk-17.0.20.101-hotspot" / "bin" / "java.exe")
    for c in cands:
        if c.is_file():
            return str(c)
    return "java"

def run(cmd):
    r = subprocess.run(cmd)
    if r.returncode != 0:
        die("command failed (%d): %s" % (r.returncode, " ".join(map(str, cmd))))

def replace_method(text, sig, new_body):
    pat = re.compile(r"(?ms)^" + re.escape(sig) + r"\n.*?^\.end method\n")
    ms = list(pat.finditer(text))
    if len(ms) != 1:
        die("method anchor count=%d for %s" % (len(ms), sig))
    return text[:ms[0].start()] + new_body + text[ms[0].end():]

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--apk", default=str(REPO / "02_apks" / "阿瑞斯病毒" / "阿瑞斯病毒_2.0.0_official.apk"))
    ap.add_argument("--out", default=str(REPO / "mod-menu" / "mod-menu-games" / "arsbd" / "build" / "tapdex" / "classes3.dex"))
    ap.add_argument("--work", default=str(REPO / "13_scratch" / "arsbd_tapdex_work"))
    a = ap.parse_args()
    apk = pathlib.Path(a.apk)
    if not apk.is_file():
        die("official apk missing: " + str(apk))
    if not BAKSMALI.is_file() or not SMALI.is_file():
        die("smali fat jars missing in " + str(SMALI_DIR))
    work = pathlib.Path(a.work)
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    with zipfile.ZipFile(apk) as z:
        hits = []
        for n in z.namelist():
            if re.fullmatch(r"classes\d*\.dex", n):
                data = z.read(n)
                if b"Lcom/taptap/sdk/kit/internal/utils/TapSignKit;" in data:
                    hits.append((n, data))
        if len(hits) != 1:
            die("expected exactly one dex containing TapSignKit, got %r" % [x[0] for x in hits])
        dex_name, orig = hits[0]
        if dex_name != "classes3.dex":
            die("expected TapSignKit in classes3.dex, got " + dex_name)
        for marker in (b"Lcom/taptap/sdk/initializer/repository/GatekeeperRepository;",
                       b"Lcom/taptap/sdk/login/impl/utils/ClientLoginUtils;"):
            if marker not in orig:
                die("missing TapTap marker " + marker.decode())
    src = work / dex_name
    src.write_bytes(orig)
    java = java_bin()
    out_smali = work / "smali"
    run([java, "-jar", str(BAKSMALI), "d", str(src), "-o", str(out_smali)])

    sign_file = out_smali / "com/taptap/sdk/kit/internal/utils/TapSignKit.smali"
    client_file = out_smali / "com/taptap/sdk/login/impl/utils/ClientLoginUtils.smali"
    gate_file = out_smali / "com/taptap/sdk/initializer/repository/GatekeeperRepository.smali"
    for p in (sign_file, client_file, gate_file):
        if not p.is_file():
            die("missing smali " + str(p))

    sign_body = ('.method public final getSign(Landroid/content/Context;)Ljava/lang/String;\n'
                 '    .registers 5\n\n'
                 '    const-string v0, "' + OFFICIAL_CERT_MD5 + '"\n\n'
                 '    return-object v0\n'
                 '.end method\n')
    t = sign_file.read_text(encoding="utf-8")
    t = replace_method(t, '.method public final getSign(Landroid/content/Context;)Ljava/lang/String;', sign_body)
    sign_file.write_text(t, encoding="utf-8")

    client_body = ('.method public final isClientLogin(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;)Z\n'
                   '    .registers 4\n\n'
                   '    const/4 v0, 0x0\n\n'
                   '    return v0\n'
                   '.end method\n')
    t = client_file.read_text(encoding="utf-8")
    t = replace_method(t, '.method public final isClientLogin(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;)Z', client_body)
    client_file.write_text(t, encoding="utf-8")

    gate_body = ('.method public final isGatekeeperLoadedSuccessfully()Z\n'
                 '    .registers 2\n\n'
                 '    const/4 v0, 0x1\n\n'
                 '    return v0\n'
                 '.end method\n')
    toast_body = ('.method private final showErrorToast(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;)V\n'
                  '    .registers 5\n\n'
                  '    return-void\n'
                  '.end method\n')
    t = gate_file.read_text(encoding="utf-8")
    t = replace_method(t, '.method public final isGatekeeperLoadedSuccessfully()Z', gate_body)
    t = replace_method(t, '.method private final showErrorToast(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;)V', toast_body)
    gate_file.write_text(t, encoding="utf-8")

    patched = work / ("patched_" + dex_name)
    run([java, "-jar", str(SMALI), "assemble", "-o", str(patched), str(out_smali)])
    b = patched.read_bytes()
    if OFFICIAL_CERT_MD5.encode() not in b:
        die("patched dex missing official cert MD5")
    for marker in (b"Lcom/taptap/sdk/kit/internal/utils/TapSignKit;",
                   b"Lcom/taptap/sdk/login/impl/utils/ClientLoginUtils;",
                   b"Lcom/taptap/sdk/initializer/repository/GatekeeperRepository;"):
        if marker not in b:
            die("patched dex lost " + marker.decode())
    if hashlib.md5(b).digest() == hashlib.md5(orig).digest():
        die("patched dex unchanged")
    out = pathlib.Path(a.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(b)
    shutil.rmtree(work)
    print("[tapdex] source=%s orig_md5=%s patched=%s size=%d md5=%s sha256=%s" % (
        dex_name, hashlib.md5(orig).hexdigest(), out, len(b), hashlib.md5(b).hexdigest(), hashlib.sha256(b).hexdigest()))
    print("[tapdex] cert_md5=%s patches=getSign,isClientLogin,isGatekeeperLoadedSuccessfully,showErrorToast" % OFFICIAL_CERT_MD5)

if __name__ == "__main__":
    main()
