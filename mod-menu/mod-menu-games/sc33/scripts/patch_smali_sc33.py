#!/usr/bin/env python3
"""生存33天 1.0.26 smali 私有补丁。

main   <smali13> <smali14>：免广告门控（classes13 SdkManager）+ TapTap 签名回灌（classes14）
plugin <smali4>：嵌套 sq_plugin 的 TapSignKit 签名回灌
"""
import re
import sys
from pathlib import Path

SIGN_MD5 = "8fa00ae1397609e5e09ff34cc43030e3"

AD_METHOD = r'''.method public SdkShowAdReward(Ljava/lang/String;)V
    .locals 3

    invoke-static {}, Lcom/starry/magic/sc33/Sc33Hooks;->shouldSkipAd()Z

    move-result v0

    if-eqz v0, :cond_sc33_ad

    const-string v0, "[SdkManager](SdkShowAdReward) sc33 skip ad -> success"

    invoke-static {v0}, Lcom/sanqi/jmybt/game37/sdk/SdkManager;->logi(Ljava/lang/String;)V

    new-instance v0, Lcom/alibaba/fastjson/JSONObject;

    invoke-direct {v0}, Lcom/alibaba/fastjson/JSONObject;-><init>()V

    const/4 v1, 0x1

    invoke-static {v1}, Ljava/lang/Boolean;->valueOf(Z)Ljava/lang/Boolean;

    move-result-object v2

    const-string v1, "result"

    invoke-virtual {v0, v1, v2}, Lcom/alibaba/fastjson/JSONObject;->put(Ljava/lang/String;Ljava/lang/Object;)Ljava/lang/Object;

    const/4 v1, 0x1

    invoke-static {v1}, Ljava/lang/Integer;->valueOf(I)Ljava/lang/Integer;

    move-result-object v2

    const-string v1, "state"

    invoke-virtual {v0, v1, v2}, Lcom/alibaba/fastjson/JSONObject;->put(Ljava/lang/String;Ljava/lang/Object;)Ljava/lang/Object;

    const-string v1, "SdkShowAdReward"

    invoke-virtual {p0, v1, v0}, Lcom/sanqi/jmybt/game37/sdk/SdkManager;->call(Ljava/lang/String;Lcom/alibaba/fastjson/JSONObject;)V

    return-void

    :cond_sc33_ad
    const-string v0, "[SdkManager](SdkShowAdReward) sc33 passthrough"

    invoke-static {v0}, Lcom/sanqi/jmybt/game37/sdk/SdkManager;->logi(Ljava/lang/String;)V

    invoke-static {p1}, Lcom/alibaba/fastjson/JSONObject;->parseObject(Ljava/lang/String;)Lcom/alibaba/fastjson/JSONObject;

    move-result-object p1

    const-string v0, "content"

    invoke-virtual {p1, v0}, Lcom/alibaba/fastjson/JSONObject;->getString(Ljava/lang/String;)Ljava/lang/String;

    move-result-object p1

    invoke-static {}, Lcom/sqwan/msdk/SQwanCore;->getInstance()Lcom/sqwan/msdk/SQwanCore;

    move-result-object v0

    iget-object v1, p0, Lcom/sanqi/jmybt/game37/sdk/SdkManager;->mContext:Landroid/content/Context;

    new-instance v2, Lcom/sanqi/jmybt/game37/sdk/SdkManager$13;

    invoke-direct {v2, p0}, Lcom/sanqi/jmybt/game37/sdk/SdkManager$13;-><init>(Lcom/sanqi/jmybt/game37/sdk/SdkManager;)V

    invoke-virtual {v0, v1, p1, v2}, Lcom/sqwan/msdk/SQwanCore;->showAdReward(Landroid/content/Context;Ljava/lang/String;Lcom/sqwan/msdk/api/SQResultListener;)V

    return-void
.end method'''

SIGN_METHOD = r'''.method public final getSign(Landroid/content/Context;)Ljava/lang/String;
    .locals 1

    # sc33 official certificate MD5 (DER)
    const-string v0, "%s"

    return-object v0
.end method''' % SIGN_MD5


def replace_method(path, signature, replacement):
    p = Path(path)
    if not p.is_file():
        raise SystemExit("missing smali: %s" % p)
    s = p.read_text(encoding="utf-8")
    start = s.find(signature)
    if start < 0:
        raise SystemExit("method not found: %s" % signature)
    if s.find(signature, start + 1) >= 0:
        raise SystemExit("method ambiguous: %s" % signature)
    end = s.find(".end method", start)
    if end < 0:
        raise SystemExit("method end not found: %s" % signature)
    end += len(".end method")
    s = s[:start] + replacement.strip() + s[end:]
    p.write_text(s, encoding="utf-8")
    print("  patched:", p.name)


def patch_sign(root):
    hits = list(Path(root).rglob("TapSignKit.smali"))
    if not hits:
        raise SystemExit("TapSignKit.smali missing under " + root)
    for p in hits:
        replace_method(p, ".method public final getSign(Landroid/content/Context;)Ljava/lang/String;", SIGN_METHOD)


def main():
    if len(sys.argv) >= 4 and sys.argv[1] == "main":
        c13, c14 = Path(sys.argv[2]), Path(sys.argv[3])
        replace_method(c13 / "com/sanqi/jmybt/game37/sdk/SdkManager.smali",
                       ".method public SdkShowAdReward(Ljava/lang/String;)V", AD_METHOD)
        patch_sign(c14)
    elif len(sys.argv) == 3 and sys.argv[1] == "plugin":
        patch_sign(sys.argv[2])
    else:
        raise SystemExit("usage: patch_smali_sc33.py main <smali13> <smali14> | plugin <plugin_smali4>")


if __name__ == "__main__":
    main()
