#!/usr/bin/env python3
# 二重螺旋 1.8.223.1（com.hero.dna.gf）TapTap 改包法静态补丁
#
# 用法: python3 patch_ezlx_smali.py <smali0_dir> <smali6_dir>
#   smali0 = classes.dex 反编译目录（hero SDK）
#   smali6 = classes6.dex 反编译目录（TapSDK）
#
# 三处必改（证据见 10_docs/二重陀螺/斌哥改包抓点.md §10/§11）：
#   1 TapSignKit.getSign             -> 官方证书 MD5（TapTap Gatekeeper sign）
#   2 Utils.getAppSignMd5            -> 官方证书 MD5（hero 请求参数 smd5）
#   3 ClientLoginUtils.isClientLogin -> false（登录路由恒 WEB）
import os
import re
import sys

CERT_MD5 = "9575b8d8c360daafdeb48bf3ffc3222b"

JOBS = [
    (
        "com/taptap/sdk/kit/internal/utils/TapSignKit.smali",
        ".method public final getSign(Landroid/content/Context;)Ljava/lang/String;",
        """.method public final getSign(Landroid/content/Context;)Ljava/lang/String;
    .registers 2

    const-string v0, "%s"

    return-object v0
.end method""" % CERT_MD5,
    ),
    (
        "com/ultrasdk/utils/Utils.smali",
        ".method public static getAppSignMd5(Landroid/content/Context;)Ljava/lang/String;",
        """.method public static getAppSignMd5(Landroid/content/Context;)Ljava/lang/String;
    .registers 2

    const-string v0, "%s"

    return-object v0
.end method""" % CERT_MD5,
    ),
    (
        "com/taptap/sdk/login/impl/utils/ClientLoginUtils.smali",
        ".method public final isClientLogin(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;)Z",
        """.method public final isClientLogin(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;)Z
    .registers 4

    const/4 v0, 0x0

    return v0
.end method""",
    ),
]


def patch_one(root, rel, sig, body):
    path = os.path.join(root, rel)
    if not os.path.isfile(path):
        raise SystemExit("ERROR: missing %s" % path)
    text = open(path, "r", encoding="utf-8").read()
    start = text.find(sig)
    if start < 0:
        raise SystemExit("ERROR: signature not found in %s: %s" % (path, sig))
    end = text.find(".end method", start)
    if end < 0:
        raise SystemExit("ERROR: .end method not found after %s" % sig)
    end += len(".end method")
    new = text[:start] + body + text[end:]
    open(path, "w", encoding="utf-8").write(new)
    print("[patch] %s -> %s" % (rel, body.splitlines()[0]))


def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: patch_ezlx_smali.py <smali0_dir> <smali6_dir>")
    smali0, smali6 = sys.argv[1], sys.argv[2]
    for rel, sig, body in JOBS:
        root = smali6 if rel.startswith("com/taptap/") else smali0
        patch_one(root, rel, sig, body)

    # 复核：三处都必须出现官方 MD5 / 恒 false
    checks = [
        (os.path.join(smali0, "com/ultrasdk/utils/Utils.smali"), CERT_MD5),
        (os.path.join(smali6, "com/taptap/sdk/kit/internal/utils/TapSignKit.smali"), CERT_MD5),
        (os.path.join(smali6, "com/taptap/sdk/login/impl/utils/ClientLoginUtils.smali"), "const/4 v0, 0x0"),
    ]
    for path, needle in checks:
        data = open(path, "r", encoding="utf-8").read()
        if needle not in data:
            raise SystemExit("ERROR: verify failed: %s missing %s" % (path, needle))
    print("[ok] 3/3 patches verified")


if __name__ == "__main__":
    main()
