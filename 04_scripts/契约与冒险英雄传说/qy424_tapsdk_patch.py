#!/usr/bin/env python3
# script-policy: {"purpose":"契约与冒险 4.26 TapTap 静态改包法：classes3.dex 内 TapSDK 三处最小补丁（签名回灌 / 登录入口恒 Web / 门闩恒放行）","inputs":"底包 APK 的 classes3.dex + 官方证书 DER 的 MD5","outputs":"补丁后的 classes3.dex（供外科 zip 组装 --replace）","boundary":"只改 TapSDK 三个方法体；禁止引入 killer/SignSpoof；不碰 so、不碰 Manifest","prior_art":"04_scripts/追迹迷城/patch_zjmc_tapsdk_static.py（同框架结构化锚点改法）","difference":"本作签名校验在服务端（TapSignKit.getSign 上报指纹），故必须做第 4 步签名回灌；登录分流锚点相同","evidence":"产物 classes3.dex 内 TapSignKit/checkSignature 两处 const-string 站点=2，官方证书 DER MD5=db3cdc54b98052bdbe18bb43abe10d1c"}
"""契约与冒险：英雄传说 4.26（com.xmgame.qiyueandmofa）TapSDK 静态改包法。

依据 skill/re-analyze/login/taptap-web-login.md「现行口径」(2026-11-11) 改包法四步：
  4) 签名回灌（必需）：TapSignKit.getSign(Context)Ljava/lang/String; 整段替换为官方证书 DER 的 MD5
     —— 本作校验点在 GatekeeperRepository 上报链路，全树只有它调 getSign
        （实测：不合规签名被服务端拒绝 ⇒ E/GODOT_Tap: 1001|TapSDK: 包名、签名错误）
  3) 登录入口恒 Web：DefaultTapLoginFragmentProvider.provide 的 aget v2,v3,v2 之后 const/4 v2, 0x3
  1) 门闩恒放行（可选，--only gate）：GatekeeperRepository.isGatekeeperLoadedSuccessfully
  2) 弹窗掐掉（可选，--only gate）：GatekeeperRepository.showErrorToast → return-void

锚点铁律：类名 + 方法签名 + 控制流结构化匹配，命中数 != 1 直接失败；不跨版本抄寄存器号/偏移。

用法：
  python qy424_tapsdk_patch.py --base-apk <apk> --work <dir> --out <classes3.dex> \
      --cert-md5 <32hex> [--only sign|web|gate] [--keep-smali]
"""
import argparse
import hashlib
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SMALI_JAR = ROOT / "01_tools" / "smali" / "smali-fat.jar"
BAKSMALI_JAR = ROOT / "01_tools" / "smali" / "baksmali-fat.jar"

TARGET_DEX = "classes3.dex"
SIGN_CLASS = "com/taptap/sdk/kit/internal/utils/TapSignKit.smali"
SIGN_SIG = "getSign(Landroid/content/Context;)Ljava/lang/String;"
PROVIDER_CLASS = "com/taptap/sdk/login/impl/ui/fragment/DefaultTapLoginFragmentProvider.smali"
PROVIDE_SIG = "provide(Lcom/taptap/sdk/login/impl/data/model/LoginRequest;)Landroid/app/Fragment;"
GATE_CLASS = "com/taptap/sdk/initializer/repository/GatekeeperRepository.smali"
GATE_SIG = "isGatekeeperLoadedSuccessfully()Z"
TOAST_SIG = "showErrorToast(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;)V"
AGET_ANCHOR = "    aget v2, v3, v2\n"
WEB_FORCE = "    aget v2, v3, v2\n\n    const/4 v2, 0x3\n"
# 第二处签名校验：游戏自带插件 com.xmgm.root_jc.android.GodotAndroidPlugin.checkSignature()
# GET_SIGNATURES → MD5 → joinToString → as_to_godot_string("bm", <md5>)，脚本 启动界面.gd::进入游戏
# 把该值与硬编码官方指纹 db3cdc54… 比对，不等即弹「请通过官方渠道下载游戏」。
SIG2_CLASS = "com/xmgm/root_jc/android/GodotAndroidPlugin.smali"
SIG2_SIG = "checkSignature()V"
SIG2_JOIN = "joinToString$default"
SIG2_CALL = "as_to_godot_string"


def fail(msg):
    raise SystemExit("ERROR: " + msg)


def blocks(text):
    out, i = [], 0
    while True:
        s = text.find("\n.method ", i)
        if s < 0:
            return out
        s += 1
        e = text.find("\n.end method", s)
        if e < 0:
            return out
        e += len("\n.end method")
        out.append((text[s:e], s, e))
        i = e


def find_block(text, sig, cls):
    hits = [b for b in blocks(text) if b[0].split("\n", 1)[0].strip().endswith(sig)]
    if len(hits) != 1:
        fail("%s 中 %s 命中 %d 处（期望 1）—— 底包结构变了，禁按旧锚点硬改" % (cls, sig, len(hits)))
    return hits[0]


def read(p):
    return p.read_text(encoding="utf-8")


def write(p, t):
    p.write_text(t, encoding="utf-8")


def patch_sign(root, md5):
    p = root / SIGN_CLASS
    text = read(p)
    blk, s, e = find_block(text, SIGN_SIG, SIGN_CLASS)
    head = blk.split("\n")
    if not head[1].strip().startswith(".registers"):
        fail("TapSignKit.getSign 头部不是 .registers（实际 %r）" % head[1])
    new = (".method public final getSign(Landroid/content/Context;)Ljava/lang/String;\n"
           "    .registers 5\n\n"
           '    const-string p1, "%s"\n\n'
           "    return-object p1\n.end method" % md5)
    write(p, text[:s] + new + text[e:])


def patch_web(root):
    p = root / PROVIDER_CLASS
    text = read(p)
    blk, s, e = find_block(text, PROVIDE_SIG, PROVIDER_CLASS)
    if blk.count(AGET_ANCHOR) != 1:
        fail("provide 内 aget v2, v3, v2 命中 %d 处（期望 1）" % blk.count(AGET_ANCHOR))
    nb = blk.replace(AGET_ANCHOR, WEB_FORCE)
    write(p, text[:s] + nb + text[e:])


def patch_gate(root):
    p = root / GATE_CLASS
    text = read(p)
    blk, s, e = find_block(text, GATE_SIG, GATE_CLASS)
    head = blk.split("\n")
    new_gate = (".method public final isGatekeeperLoadedSuccessfully()Z\n"
                "    .registers 2\n\n"
                "    const/4 v0, 0x1\n\n"
                "    return v0\n.end method")
    text = text[:s] + new_gate + text[e:]
    blk2, s2, e2 = find_block(text, TOAST_SIG, GATE_CLASS)
    reg = [l for l in blk2.split("\n") if l.strip().startswith((".registers", ".locals"))]
    if not reg:
        fail("showErrorToast 无 .registers/.locals")
    new_toast = ".method private final showErrorToast(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;)V\n%s\n\n    return-void\n.end method" % reg[0]
    write(p, text[:s2] + new_toast + text[e2:])


def patch_sig2(root, md5):
    """checkSignature() 内 joinToString$default 之后的 move-result-object 换成官方指纹常量。"""
    p = root / SIG2_CLASS
    text = read(p)
    blk, s, e = find_block(text, SIG2_SIG, SIG2_CLASS)
    if blk.count(SIG2_JOIN) != 1:
        fail("%s 中 %s 命中 %d 处（期望 1）" % (SIG2_CLASS, SIG2_JOIN, blk.count(SIG2_JOIN)))
    lines = blk.split("\n")
    idx = [i for i, l in enumerate(lines) if SIG2_JOIN in l]
    i = idx[0] + 1
    while i < len(lines) and not lines[i].strip():
        i += 1
    if not lines[i].strip().startswith("move-result-object "):
        fail("joinToString$default 后不是 move-result-object（实际 %r）" % lines[i])
    reg = lines[i].strip().split()[-1]
    lines[i] = "    const-string %s, \"%s\"" % (reg, md5)
    # 后续必须仍是 as_to_godot_string(…, reg)，否则补丁无意义
    window = lines[i:i + 8]
    tail = "\n".join(window)
    if SIG2_CALL not in tail or not any((reg + "}") in l or (reg + ",") in l or l.strip().endswith(reg) for l in window):
        fail("替换后未见以 %s 为实参的 as_to_godot_string，锚点结构变了" % reg)
    write(p, text[:s] + "\n".join(lines) + text[e:])
    return reg


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base-apk", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--cert-md5", required=True)
    ap.add_argument("--only", default="sign,web", help="逗号分隔：sign,web,gate")
    ap.add_argument("--keep-smali", action="store_true")
    a = ap.parse_args()

    md5 = a.cert_md5.strip().lower()
    if len(md5) != 32 or any(c not in "0123456789abcdef" for c in md5):
        fail("--cert-md5 不是 32 位 hex: %r" % a.cert_md5)
    only = {x.strip() for x in a.only.split(",") if x.strip()}
    if not only <= {"sign", "web", "gate", "sig2"}:
        fail("--only 含未知项 %r" % only)

    work = Path(a.work)
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    dex = work / TARGET_DEX
    with zipfile.ZipFile(a.base_apk) as z:
        dex.write_bytes(z.read(TARGET_DEX))
    print("  底包 %s %d B md5=%s" % (TARGET_DEX, dex.stat().st_size, hashlib.md5(dex.read_bytes()).hexdigest()))

    smali = work / "smali"
    print("  baksmali …")
    r = subprocess.run(["java", "-jar", str(BAKSMALI_JAR), "d", str(dex), "-o", str(smali)],
                       capture_output=True, text=True)
    if r.returncode != 0:
        print(r.stdout[-800:], r.stderr[-800:])
        fail("baksmali 失败")
    before = sorted(p.relative_to(smali).as_posix() for p in smali.rglob("*.smali"))

    if "sign" in only:
        patch_sign(smali, md5)
        print("  ✓ 签名回灌 TapSignKit.getSign → %s" % md5)
    if "web" in only:
        patch_web(smali)
        print("  ✓ 登录入口恒 Web DefaultTapLoginFragmentProvider.provide")
    if "gate" in only:
        patch_gate(smali)
        print("  ✓ 门闩恒 true + 弹窗 return-void GatekeeperRepository")
    if "sig2" in only:
        reg = patch_sig2(smali, md5)
        print("  ✓ 游戏自校验 checkSignature 回灌官方指纹（joinToString 结果 → %s）" % reg)

    outdex = work / "patched.dex"
    print("  smali assemble …")
    r = subprocess.run(["java", "-jar", str(SMALI_JAR), "a", str(smali), "-o", str(outdex)],
                       capture_output=True, text=True)
    if r.returncode != 0:
        print(r.stdout[-2000:], r.stderr[-2000:])
        fail("smali 汇编失败")
    after = sorted(p.relative_to(smali).as_posix() for p in smali.rglob("*.smali"))
    if before != after:
        fail("smali 文件集合被改动（%d → %d）" % (len(before), len(after)))

    blob = outdex.read_bytes()
    if b"com/taptap" not in blob:
        fail("产物缺 com/taptap（不是同一个 dex 了）")
    # dex 字符串池会去重 ⇒ 字面量只存 1 条；「两处」要看 smali 侧的 const-string 站点数
    sites = 0
    for sf in smali.rglob("*.smali"):
        t = sf.read_text(encoding="utf-8", errors="replace")
        sites += t.count('"%s"' % md5)
    want = sum(1 for k in ("sign", "sig2") if k in only)
    if want and sites != want:
        fail("smali 内指纹 const-string 站点 %d 处 ≠ 预期 %d 处" % (sites, want))
    if want and md5.encode() not in blob:
        fail("产物 dex 内没有指纹字面量（字符串池应保留 1 条）")
    if "sig2" in only and b"checkSignature" not in blob:
        fail("产物缺 checkSignature（sig2 没落地）")
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(outdex, a.out)
    if not a.keep_smali:
        shutil.rmtree(smali, ignore_errors=True)
    print("  ✓ %s %d B md5=%s (classes %d, 补丁 %s, 指纹站点 %d)"
          % (a.out, Path(a.out).stat().st_size, hashlib.md5(Path(a.out).read_bytes()).hexdigest(),
             len(before), ",".join(sorted(only)), sites))


if __name__ == "__main__":
    main()
