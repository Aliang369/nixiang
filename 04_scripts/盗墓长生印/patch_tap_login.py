#!/usr/bin/env python3
# 盗墓长生印 3.3.8 (com.beipai.csj.daomu) · TapTap 四处静态改点（幂等）
# 用法: python3 patch_tap_login.py <smali_root>   # smali_root = classes3.dex 的反编译根
# 判据: 见 10_docs/盗墓长生印/静态分析_TapTap与移植结论.md
import sys, os

ROOT = sys.argv[1]
# 官方证书 DER 的 MD5（apksigner --print-certs 的 certificate MD5 digest；
# SDK 侧 CommonUtils.getHashString 输出小写无分隔 32 hex）
SIGN_MD5 = "dc587907680a54367226265f3b43dc51"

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

# 2) 验签失败提示置空
p, t = load("com/taptap/sdk/initializer/repository/GatekeeperRepository.smali")
t = replace_method(t,
    ".method private final showErrorToast(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;)V",
    """.method private final showErrorToast(Lcom/taptap/sdk/common/network/throwable/TapNetworkException;)V
    .registers 3

    return-void
.end method""")
open(p, "w", encoding="utf-8").write(t)

# 3) 登录路由恒 WEB：provide() 取完 when 映射值后覆盖成 3（WhenMappings: CLIENT=1/CLOUD_GAME=2/WEB=3）
p, t = load("com/taptap/sdk/login/impl/ui/fragment/DefaultTapLoginFragmentProvider.smali")
needle = "aget v2, v3, v2"
cnt = t.count(needle)
if cnt != 1:
    raise SystemExit("aget anchor count=%d (expect 1)" % cnt)
i = t.find(needle) + len(needle)
tail = t[i:i + 40]
if "const/4 v2, 0x3" not in tail:
    t = t[:i] + "\n\n    const/4 v2, 0x3" + t[i:]
    open(p, "w", encoding="utf-8").write(t)

# 4) 签名回灌：getSign 直接返回官方证书 MD5
p, t = load("com/taptap/sdk/kit/internal/utils/TapSignKit.smali")
t = replace_method(t, ".method public final getSign(Landroid/content/Context;)Ljava/lang/String;",
""".method public final getSign(Landroid/content/Context;)Ljava/lang/String;
    .registers 2

    const-string v0, "%s"

    return-object v0
.end method""" % SIGN_MD5)
open(p, "w", encoding="utf-8").write(t)

print("PATCH_OK sign=%s" % SIGN_MD5)
