#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
爆裂防线 TapTap 改包法（官方 classes.dex 静态 smali 补丁，锚点按底包现取现验）

对 1.03.02 底包 classes.dex 执行（同时满足 A1 四处补丁与现行口径 TapSignKit 签名回灌）：
  ① GatekeeperRepository.isGatekeeperLoadedSuccessfully()Z -> 恒 true
  ② GatekeeperRepository.showErrorToast(TapNetworkException)V -> return-void（保留原 .registers）
  ③ DefaultTapLoginFragmentProvider.provide(LoginRequest)Fragment -> 唯一 `aget v2, v3, v2` 后插 `const/4 v2, 0x3`
     （已核 1.03.02 WhenMappings：1=Client、2=CloudGame、3=WebLoginFragment）
  ④ ClientLoginUtils.isClientLogin(Activity,Actions)Z -> 恒 false
  ⑤ TapSignKit.getSign(Context)Ljava/lang/String; -> 恒返回底包官方证书 DER 的 MD5（签名回灌）

不复活运行时 SignSpoof，不改旧框架 StarryApp/StarryInitProvider；
TapSDK native 层读签名由 A5 killer dex 承担（Guard 校验后由私有 PayloadLoader 装载）。
"""
import argparse
import hashlib
import re
import shutil
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SMALI_DIR = REPO / "01_tools" / "smali"
sys.path.insert(0, str(Path(__file__).resolve().parent))
from blfx_build_killer_dex import cert_der_from_v1, cert_der_from_signing_block  # noqa: E402


def die(msg):
    print("ERROR: " + msg, file=sys.stderr)
    sys.exit(1)


def java_bin():
    cands = []
    if __import__("os").environ.get("NIXIANG_JAVA17"):
        j = Path(__import__("os").environ["NIXIANG_JAVA17"])
        cands += [j / "bin" / "java.exe", j / "bin" / "java"]
    cands += [
        Path("C:/Program Files/Microsoft/jdk-17.0.20.101-hotspot/bin/java.exe"),
        Path("java"),
    ]
    for c in cands:
        if str(c) == "java" or c.is_file():
            return str(c)
    return "java"


def smali_runner(main_class, fat_jar):
    java = java_bin()
    if fat_jar.is_file():
        return [java, "-jar", str(fat_jar)]
    jars = [str(p) for p in sorted(SMALI_DIR.glob("*.jar"))]
    if not jars:
        die("01_tools/smali 下无 jar")
    return [java, "-cp", __import__("os").pathsep.join(jars), main_class]


def find_one_method(text, name_desc_re, label):
    pat = re.compile(r"^\.method [^\n]* " + name_desc_re + r"[^\n]*\n.*?^\.end method[^\n]*", re.S | re.M)
    hits = list(pat.finditer(text))
    if len(hits) != 1:
        die("方法锚点 %s 命中 %d 次（期望 1）" % (label, len(hits)))
    return hits[0]


def replace_body(text, name_desc_re, instructions, label):
    m = find_one_method(text, name_desc_re, label)
    header = m.group(0).split("\n", 1)[0] + "\n"
    rm = re.search(r"^[ \t]*\.registers[ \t]+(\d+)[ \t]*$", m.group(0), re.M)
    if not rm:
        die(label + " 缺 .registers")
    nreg = int(rm.group(1))
    if nreg < 2:
        die("%s .registers=%d 过小" % (label, nreg))
    repl = header + "    .registers %d\n\n" % nreg + instructions.strip("\n") + "\n.end method"
    return text[:m.start()] + repl + text[m.end():]


def extract_body(text, name_desc_re, label):
    return find_one_method(text, name_desc_re, label).group(0)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--apk", default=str(REPO / "02_apks/爆裂防线.apk"))
    ap.add_argument("--out", default=str(REPO / "13_scratch/blfx/patched/classes.dex"))
    ap.add_argument("--work", default=str(REPO / "13_scratch/blfx/tapdex_work"))
    ap.add_argument("--keep-work", action="store_true")
    a = ap.parse_args()

    apk = Path(a.apk).resolve()
    out = Path(a.out).resolve()
    work = Path(a.work).resolve()
    if not apk.is_file():
        die("底包不存在: %s" % apk)

    der = cert_der_from_v1(apk) or cert_der_from_signing_block(apk)
    if not der:
        die("无法从底包提取官方证书 DER")
    cert_md5 = hashlib.md5(der).hexdigest()
    print("[tap] 官方证书 DER=%dB md5=%s" % (len(der), cert_md5))

    baksmali = smali_runner("org.jf.baksmali.Main", SMALI_DIR / "baksmali-fat.jar")
    smali = smali_runner("org.jf.smali.Main", SMALI_DIR / "smali-fat.jar")

    if work.exists():
        shutil.rmtree(work)
    dec = work / "dec"
    dec.mkdir(parents=True, exist_ok=True)

    print("[1/6] 提取底包 classes.dex -> %s" % work)
    with zipfile.ZipFile(apk) as z:
        raw = z.read("classes.dex")
    src_dex = work / "classes_orig.dex"
    src_dex.write_bytes(raw)
    orig_methods = struct.unpack("<I", raw[0x58:0x5C])[0]
    if orig_methods >= 65500:
        die("底包 classes.dex method_ids 过高 (%d)，改包前须先换落位" % orig_methods)

    r = subprocess.run(baksmali + ["d", str(src_dex), "-o", str(dec), "-j", "8"])
    if r.returncode != 0:
        die("baksmali rc=%d" % r.returncode)
    orig_classes = sorted(str(p.relative_to(dec)) for p in dec.rglob("*.smali"))

    p1 = dec / "com/taptap/sdk/initializer/repository/GatekeeperRepository.smali"
    t1 = p1.read_text(encoding="utf-8")
    t1 = replace_body(t1, r"isGatekeeperLoadedSuccessfully\(\)Z",
                      "    const/4 v0, 0x1\n\n    return v0", "GatekeeperRepository.isGatekeeperLoadedSuccessfully")
    t1 = replace_body(t1, r"showErrorToast\(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;\)V",
                      "    return-void", "GatekeeperRepository.showErrorToast")
    p1.write_text(t1, encoding="utf-8")
    print("[2/6] ① 门闩恒 true + ② 弹窗 no-op 已打")

    p2 = dec / "com/taptap/sdk/login/impl/ui/fragment/DefaultTapLoginFragmentProvider.smali"
    t2 = p2.read_text(encoding="utf-8")
    mprov = find_one_method(t2, r"provide\(Lcom/taptap/sdk/login/impl/data/model/LoginRequest;\)Landroid/app/Fragment;", "provide")
    body = mprov.group(0)
    if "WebLoginFragment" not in body:
        die("provide 内未找到 WebLoginFragment 分支，SDK 路由结构已变")
    anchor = "    aget v2, v3, v2\n"
    if body.count(anchor) != 1:
        die("provide 内 aget v2,v3,v2 锚点 %d 次（期望 1）" % body.count(anchor))
    new_body = body.replace(anchor, anchor + "    const/4 v2, 0x3\n", 1)
    t2 = t2[:mprov.start()] + new_body + t2[mprov.end():]
    p2.write_text(t2, encoding="utf-8")
    print("[3/6] ③ provide -> WebLoginFragment (0x3) 已打")

    p3 = dec / "com/taptap/sdk/login/impl/utils/ClientLoginUtils.smali"
    t3 = p3.read_text(encoding="utf-8")
    t3 = replace_body(t3, r"isClientLogin\(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;\)Z",
                      "    const/4 v0, 0x0\n\n    return v0", "ClientLoginUtils.isClientLogin")
    p3.write_text(t3, encoding="utf-8")
    print("[4/6] ④ isClientLogin 恒 false 已打")

    p4 = dec / "com/taptap/sdk/kit/internal/utils/TapSignKit.smali"
    t4 = p4.read_text(encoding="utf-8")
    t4 = replace_body(t4, r"getSign\(Landroid/content/Context;\)Ljava/lang/String;",
                      '    const-string v0, "%s"\n\n    return-object v0' % cert_md5, "TapSignKit.getSign")
    p4.write_text(t4, encoding="utf-8")
    print("[5/6] ⑤ TapSignKit.getSign 官方 MD5 回灌已打")

    out.parent.mkdir(parents=True, exist_ok=True)
    tmp_dex = work / "classes_patched.dex"
    r = subprocess.run(smali + ["assemble", str(dec), "-o", str(tmp_dex), "-j", "8"])
    if r.returncode != 0:
        die("smali assemble rc=%d" % r.returncode)

    data = tmp_dex.read_bytes()
    new_methods = struct.unpack("<I", data[0x58:0x5C])[0]
    if len(data) < 1000 or new_methods > 65536:
        die("产物 dex 方法数/体积异常: size=%d methods=%d" % (len(data), new_methods))

    # 反编译成品回读核对（不信源文件）
    vdec = work / "verify_dec"
    r = subprocess.run(baksmali + ["d", str(tmp_dex), "-o", str(vdec), "-j", "8"])
    if r.returncode != 0:
        die("成品 baksmali 回读失败 rc=%d" % r.returncode)
    new_classes = sorted(str(p.relative_to(vdec)) for p in vdec.rglob("*.smali"))
    if new_classes != orig_classes:
        die("改包前后类集合发生变化")

    v1 = (vdec / "com/taptap/sdk/initializer/repository/GatekeeperRepository.smali").read_text(encoding="utf-8")
    if "const/4 v0, 0x1" not in extract_body(v1, r"isGatekeeperLoadedSuccessfully\(\)Z", "verify gatekeeper"):
        die("成品门闩补丁回读不符")
    b_toast = extract_body(v1, r"showErrorToast\(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;\)V", "verify toast")
    if "invoke-" in b_toast or "return-void" not in b_toast:
        die("成品 showErrorToast 补丁回读不符")
    v2 = (vdec / "com/taptap/sdk/login/impl/ui/fragment/DefaultTapLoginFragmentProvider.smali").read_text(encoding="utf-8")
    b_prov = extract_body(v2, r"provide\(Lcom/taptap/sdk/login/impl/data/model/LoginRequest;\)Landroid/app/Fragment;", "verify provide")
    if "aget v2, v3, v2" not in b_prov or "const/4 v2, 0x3" not in b_prov.split("aget v2, v3, v2", 1)[1][:40]:
        die("成品 provide WEB 分支回读不符")
    v3 = (vdec / "com/taptap/sdk/login/impl/utils/ClientLoginUtils.smali").read_text(encoding="utf-8")
    if "const/4 v0, 0x0" not in extract_body(v3, r"isClientLogin\(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;\)Z", "verify isClientLogin"):
        die("成品 isClientLogin 补丁回读不符")
    v4 = (vdec / "com/taptap/sdk/kit/internal/utils/TapSignKit.smali").read_text(encoding="utf-8")
    if cert_md5 not in extract_body(v4, r"getSign\(Landroid/content/Context;\)Ljava/lang/String;", "verify getSign"):
        die("成品 TapSignKit.getSign MD5 回读不符")

    out.write_bytes(data)
    print("[ok] %s size=%d md5=%s method_ids=%d(原%d) classes=%d(不变) 成品回读 5/5 PASS" % (
        out, len(data), hashlib.md5(data).hexdigest(), new_methods, orig_methods, len(new_classes)))
    if not a.keep_work:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    main()
