#!/usr/bin/env python3
# script-policy: {"purpose":"战双帕弥什 · TapSDK 4.7.2 改包法四步（签名回灌 / 门闩放行 / 弹窗掐掉 / 登录恒 Web）","inputs":"baksmali 出的 classes.dex smali 树","outputs":"原地修改后的 smali 树（幂等）","boundary":"只改 com/taptap 的 4 个方法体；不动游戏侧与 Kuro 侧逻辑","evidence":"skill/re-analyze/login/taptap-web-login.md 改包法四步 + 本作实测锚点"}
"""战双帕弥什 · TapSDK 改包法四步（原地、幂等）。

四个改点（全部在 classes.dex）：
  1 TapSignKit.getSign(Context)String        -> 返回官方证书 DER 的 MD5 常量（签名回灌，必需）
  2 InitializerServiceImpl.checkInitialize(Z)Z -> 恒 true（初始化门闩放行）
  3 GatekeeperRepository.showErrorToast(...)V  -> return-void（验签失败弹窗掐掉）
  4 ClientLoginHandler.canHandle(Activity,LoginRequest)Z -> 恒 false（跳过客户端 SSO ⇒ 落到 WebLoginHandler）
    注：不能改 SysExtKt.isTapInstalled —— 那条判断与登录入口无关（实测客户端仍被拉起）

用法:
  python zspms_taptap_patch.py --tree <smali根> [--official-md5 f79196e8...]
"""
import argparse, os, re, sys

OFFICIAL_MD5 = "f79196e8b3abb2fccabf2b66b96db75b"

PATCHES = [
    ("com/taptap/sdk/kit/internal/utils/TapSignKit.smali",
     r"\.method public final getSign\(Landroid/content/Context;\)Ljava/lang/String;",
     'const-string v0, "{md5}"\n\n    return-object v0'),
    ("com/taptap/sdk/initializer/service/InitializerServiceImpl.smali",
     r"\.method public checkInitialize\(Z\)Z",
     "const/4 v0, 0x1\n\n    return v0"),
    ("com/taptap/sdk/initializer/repository/GatekeeperRepository.smali",
     r"\.method private final showErrorToast\(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;\)V",
     "return-void"),
    ("com/taptap/sdk/login/internal/handlers/client/ClientLoginHandler.smali",
     r"\.method public canHandle\(Landroid/app/Activity;Lcom/taptap/sdk/login/internal/bean/LoginRequest;\)Z",
     "const/4 p1, 0x0\n\n    return p1"),
]


def patch_one(path, header_re, body_tpl, md5):
    s = open(path, encoding="utf-8").read()
    m = re.search(header_re + r"[ \t]*\r?\n[ \t]*\.(?:registers|locals)[^\n]*\n", s)
    if not m:
        return "未命中"
    start = m.end()
    end = s.find(".end method", start)
    if end < 0:
        return "无 .end method"
    regs = re.search(r"\.(registers|locals)\s+(\d+)", m.group(0))
    regline = ".%s %s" % (regs.group(1), regs.group(2))
    body = body_tpl.format(md5=md5)
    new = s[:m.start()] + m.group(0).split("\n")[0] + "\n    " + regline + "\n\n    " + body + "\n\n" + s[end:]
    # 压缩多余空行
    new = re.sub(r"\n{3,}", "\n\n", new)
    if new == s:
        return "无变化"
    open(path, "w", encoding="utf-8", newline="").write(new)
    return "已改"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tree", required=True)
    ap.add_argument("--official-md5", default=OFFICIAL_MD5)
    a = ap.parse_args()
    bad = 0
    for rel, hdr, tpl in PATCHES:
        p = os.path.join(a.tree, rel)
        if not os.path.isfile(p):
            print("MISS  %s" % rel); bad += 1; continue
        st = patch_one(p, hdr, tpl, a.official_md5)
        print("%-5s %s" % (st, rel))
        if st in ("未命中", "无 .end method", "MISS"):
            bad += 1
    print("RESULT: %s" % ("FAIL (%d)" % bad if bad else "PASS 四处改点全部落地"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
