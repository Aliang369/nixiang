#!/usr/bin/env python3
# 蓝色星原：旅谣 (com.manjuu.promilia 1.0.1 / TapTap SC011) — TapTap 改包法 dex 补丁
#
# 依据：skill/re-analyze/login/taptap-web-login.md「现行口径」（包内 TapSDK 静态可达 ⇒ 改包法）
#       10_docs/蓝色星原/实现与挂点.md §10-§11（SDK 4.9.3 两处断点，smali 已核）
#
# 两处补丁（都在 classes3.dex；锚点漂移即 FAIL，绝不静默跳过）：
#   1) TapSignKit.getSign(Context)String  → 恒返回官方证书 DER md5（回灌）
#      不回灌 ⇒ native TapSdkCore 初始化 1001「包名、签名错误」⇒ 登录链路直接断
#   2) LoginTypes$Companion.from(Activity, Actions) → 两处 checkNotNullParameter 之后短路成 WEB
#      重签后客户端 SSO 必失败且无回退（装 TapTap 客户端的机器上）
#
# 不做：GatekeeperRepository.showErrorToast（classes2）— 回灌后 gatekeeper 成功，用不到；
#      少改一个官方 dex = 少一份 ACE 风险面（ACE 按 dex 字节校验，终末地实锤）。
#
# 用法：
#   python 04_scripts/蓝色星原/lsxytly_taptap_dexpatch.py --base-apk 02_apks/蓝色星原/promilia_1.0.1_official_taptap.apk --out-dir 07_patched/蓝色星原/surgical/tapdex
#   python 04_scripts/蓝色星原/lsxytly_taptap_dexpatch.py --verify 08_output/蓝色星原/xxx.apk
import argparse
import hashlib
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEX = "classes3.dex"
CERT_MD5 = "57262eb0168c2126a4d3df07e0dd5191"   # 官包 CN=APMJ 证书 DER md5（两次独立计算一致）
BAKSMALI = ROOT / "01_tools" / "smali" / "baksmali-fat.jar"
SMALI = ROOT / "01_tools" / "smali" / "smali-fat.jar"
GETSIGN = "com/taptap/sdk/kit/internal/utils/TapSignKit.smali"
FROMCLS = "com/taptap/sdk/login/impl/data/model/LoginTypes$Companion.smali"


def die(msg):
    print("ERROR: " + msg, file=sys.stderr)
    raise SystemExit(1)


def md5f(p):
    h = hashlib.md5()
    with open(p, "rb") as f:
        for c in iter(lambda: f.read(1 << 20), b""):
            h.update(c)
    return h.hexdigest()


def run(cmd):
    print("  $ " + " ".join(str(c) for c in cmd))
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        print(r.stdout[-3000:])
        print(r.stderr[-3000:], file=sys.stderr)
        die("命令失败(rc=%d): %s" % (r.returncode, cmd[0]))
    return r


def patch_getsign(text):
    pat = re.compile(r"\.method public final getSign\(Landroid/content/Context;\)Ljava/lang/String;\n.*?\n\.end method", re.S)
    hits = pat.findall(text)
    if len(hits) != 1:
        die("TapSignKit.getSign 锚点命中 %d 处（期望 1）" % len(hits))
    new = ("\n".join([
        ".method public final getSign(Landroid/content/Context;)Ljava/lang/String;",
        "    .registers 7",
        "    .param p1, \"context\"    # Landroid/content/Context;",
        "",
        "    const-string v0, \"" + CERT_MD5 + "\"",
        "",
        "    return-object v0",
        ".end method",
    ]))
    return pat.sub(lambda m: new, text)


def patch_from(text):
    pat = re.compile(r"\.method public final from\(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;\)Lcom/taptap/sdk/login/impl/data/model/LoginTypes;\n.*?\n\.end method", re.S)
    hits = pat.findall(text)
    if len(hits) != 1:
        die("LoginTypes$Companion.from(Activity,Actions) 锚点命中 %d 处（期望 1）" % len(hits))
    block = hits[0]
    i1 = block.find("checkNotNullParameter")
    if i1 < 0:
        die("from 方法体里找不到 checkNotNullParameter（锚点漂移）")
    i2 = block.find("checkNotNullParameter", i1 + 1)
    if i2 < 0:
        die("from 方法体里第二处 checkNotNullParameter 缺失（锚点漂移）")
    eol = block.find("\n", i2)
    if eol < 0:
        die("from 方法体结构异常（无换行）")
    inject = ("\n".join([
        "",
        "    .line 46",
        "    sget-object v0, Lcom/taptap/sdk/login/impl/data/model/LoginTypes;->WEB:Lcom/taptap/sdk/login/impl/data/model/LoginTypes;",
        "",
        "    return-object v0",
    ]))
    nb = block[:eol + 1] + inject + block[eol + 1:]
    return text.replace(block, nb)


def patch_apk(base_apk, out_dir):
    base = Path(base_apk)
    if not base.is_file():
        die("底包不存在: %s" % base)
    out = Path(out_dir)
    work = out / "_work"
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True, exist_ok=True)

    with zipfile.ZipFile(base) as z:
        data = z.read(DEX)
    src_dex = work / DEX
    src_dex.write_bytes(data)
    print("[0] %s %d B md5=%s" % (DEX, len(data), hashlib.md5(data).hexdigest()))
    if data[:4] != b"dex\n" or data[7] != 0:
        die("不是合法 dex 头: %r" % data[:8])

    dec = work / "dec"
    print("[1] baksmali 全量反编译 %s -> %s" % (DEX, dec))
    run(["java", "-jar", BAKSMALI, "d", src_dex, "-o", dec])

    gs = dec / GETSIGN
    fr = dec / FROMCLS
    if not gs.is_file():
        die("缺 smali: %s" % GETSIGN)
    if not fr.is_file():
        die("缺 smali: %s" % FROMCLS)
    t = gs.read_text(encoding="utf-8")
    gs.write_text(patch_getsign(t), encoding="utf-8")
    print("[2] TapSignKit.getSign -> 常量 %s" % CERT_MD5)
    t = fr.read_text(encoding="utf-8")
    fr.write_text(patch_from(t), encoding="utf-8")
    print("[3] LoginTypes$Companion.from -> 短路 WEB")

    out_dex = out / DEX
    print("[4] smali assemble -> %s" % out_dex)
    run(["java", "-jar", SMALI, "a", dec, "-o", out_dex])
    nb = out_dex.read_bytes()
    if nb[:4] != b"dex\n":
        die("产物不是 dex 头")
    print("  new %s %d B md5=%s" % (DEX, len(nb), hashlib.md5(nb).hexdigest()))

    print("[5] 回读自校验（反编译产物 smali 再断言）")
    vdec = work / "verify"
    run(["java", "-jar", BAKSMALI, "d", out_dex, "-o", vdec, "--classes",
         "Lcom/taptap/sdk/kit/internal/utils/TapSignKit;,Lcom/taptap/sdk/login/impl/data/model/LoginTypes$Companion;"])
    vgs = (vdec / GETSIGN).read_text(encoding="utf-8")
    m = re.search(r"\.method public final getSign\(Landroid/content/Context;\)Ljava/lang/String;\n(.*?)\n\.end method", vgs, re.S)
    if not m:
        die("回读: getSign 方法缺失")
    body = m.group(1)
    errs = []
    if CERT_MD5 not in body:
        errs.append("getSign 未回灌官方证书 md5")
    if "getPackageManager" in body or "getPackageInfo" in body:
        errs.append("getSign 仍调用 PackageManager（原实现残留）")
    if "return-object" not in body:
        errs.append("getSign 无 return-object")
    vfr = (vdec / FROMCLS).read_text(encoding="utf-8")
    m2 = re.search(r"\.method public final from\(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;\)Lcom/taptap/sdk/login/impl/data/model/LoginTypes;\n(.*?)\n\.end method", vfr, re.S)
    if not m2:
        errs.append("回读: from 方法缺失")
    else:
        b2 = m2.group(1)
        i = b2.find("LoginTypes;->WEB")
        if i < 0:
            errs.append("from 未短路成 WEB")
        elif "return-object" not in b2[i:]:
            errs.append("from 的 WEB 分支后无 return-object")
        if "isClientLogin" in b2[:i] if i > 0 else False:
            errs.append("from 的 isClientLogin 调用仍在 WEB 短路之前")
    if errs:
        for e in errs:
            print("  FAIL " + e)
        die("自校验失败 %d 处，产物不可用" % len(errs))
    print("  自校验通过：getSign 恒常量为官方 md5；from 短路 WEB 且在 return-object 之前无客户端分支")
    print("[done] %s" % out_dex)
    return 0


def verify(apk):
    p = Path(apk)
    if not p.is_file():
        die("APK 不存在: %s" % p)
    with zipfile.ZipFile(p) as z:
        names = set(z.namelist())
        if "classes8.dex" not in names:
            die("不是星空包（缺 classes8.dex）")
        d = z.read(DEX)
    md5 = hashlib.md5(d).hexdigest()
    ok_cert = d.find(CERT_MD5.encode()) >= 0
    ok_web = d.find(b"LoginTypes;->WEB") >= 0
    print("  %s in apk: %d B md5=%s" % (DEX, len(d), md5))
    print("  含官方证书 md5: %s" % ok_cert)
    print("  (WEB 常量在未改类里也存在，此项仅作存在性参考: %s)" % ok_web)
    if not ok_cert:
        die("包内 classes3.dex 未回灌官方证书 md5 ⇒ TapTap 登录链路必断")
    print("  VERIFY OK")
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base-apk")
    ap.add_argument("--out-dir")
    ap.add_argument("--verify")
    a = ap.parse_args()
    if a.verify:
        return verify(a.verify)
    if not a.base_apk or not a.out_dir:
        die("需要 --base-apk 与 --out-dir（或用 --verify <apk>）")
    return patch_apk(a.base_apk, a.out_dir)


if __name__ == "__main__":
    raise SystemExit(main())
