#!/usr/bin/env python3
# 流放地牢 1.0 · TapTap 验签/登录四处静态改点（幂等，仅 classes2.dex）
# 用法: python3 patch_tap_login.py <smali_root>
# 依据: 10_docs/流放地牢/静态分析_TapTap与抓点_20261129.md
import sys, re, os

ROOT = sys.argv[1]
SIGN_MD5 = "adbc803ef6afd19016b8d0ca12c2b600"   # 官方 cert.der(DER) 的 MD5

def load(rel):
    p = os.path.join(ROOT, rel)
    if not os.path.exists(p):
        raise SystemExit("missing " + p)
    return p, open(p, encoding="utf-8").read()

def replace_method(text, sig, body):
    i = text.find(sig)
    if i < 0:
        raise SystemExit("method not found: " + sig)
    j = text.find(".end method", i)
    if j < 0:
        raise SystemExit("end method not found: " + sig)
    j += len(".end method")
    return text[:i] + body.strip() + text[j:]

# 1) 初始化门闩恒放行
p, t = load("com/taptap/sdk/initializer/service/InitializerServiceImpl.smali")
t = replace_method(t, ".method public checkInitialize(Z)Z", """.method public checkInitialize(Z)Z
    .registers 2
    const/4 v0, 0x1
    return v0
.end method""")
open(p, "w", encoding="utf-8").write(t)

# 2) 验签失败弹窗置空
p, t = load("com/taptap/sdk/initializer/repository/GatekeeperRepository.smali")
t = replace_method(t, ".method private final showErrorToast(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;)V", """.method private final showErrorToast(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;)V
    .registers 3
    return-void
.end method""")
open(p, "w", encoding="utf-8").write(t)

# 3) 登录入口恒 Web
p, t = load("com/taptap/sdk/login/impl/ui/fragment/DefaultTapLoginFragmentProvider.smali")
needle = "aget v2, v3, v2"
if "const/4 v2, 0x3\n\n    .line" not in t:
    i = t.find(needle)
    if i < 0:
        raise SystemExit("aget not found")
    j = i + len(needle)
    t = t[:j] + "\n\n    const/4 v2, 0x3" + t[j:]
    open(p, "w", encoding="utf-8").write(t)

# 4) 签名回灌（官方证书 MD5）
p, t = load("com/taptap/sdk/kit/internal/utils/TapSignKit.smali")
t = replace_method(t, ".method public final getSign(Landroid/content/Context;)Ljava/lang/String;", """.method public final getSign(Landroid/content/Context;)Ljava/lang/String;
    .registers 2
    const-string v0, "%s"
    return-object v0
.end method""" % SIGN_MD5)
open(p, "w", encoding="utf-8").write(t)

print("patched:", ROOT)
