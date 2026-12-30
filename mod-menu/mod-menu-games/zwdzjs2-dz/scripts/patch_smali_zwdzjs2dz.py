#!/usr/bin/env python3
"""植物大战僵尸2 4.3.42 TapTap（定制）smali 补丁：TapTap 静态验签/Web 登录 + 启动退出守卫。"""
import os
import sys

SIGN_MD5 = "490eb8f6e7d146a1763b455ebbcc0fd9"

def fail(msg):
    raise SystemExit("ERROR: " + msg)

def replace_method(path, signature, body, must_contain=None):
    if not os.path.isfile(path):
        fail("missing " + path)
    text = open(path, encoding="utf-8").read()
    if body.strip() in text:
        print("[skip] already patched:", path)
        return
    start = text.find(signature)
    if start < 0:
        fail("method not found in %s: %s" % (path, signature))
    end = text.find(".end method", start)
    if end < 0:
        fail("end method not found in " + path)
    end += len(".end method")
    old = text[start:end]
    if must_contain:
        for needle in must_contain:
            if needle not in old:
                fail("method identity changed in %s: missing %s" % (path, needle))
    patched = text[:start] + body.strip() + text[end:]
    open(path, "w", encoding="utf-8").write(patched)
    print("[patch]", path)

def main():
    if len(sys.argv) != 4:
        fail("usage: patch_smali_zwdzjs2dz.py <classes_smali> <classes6_smali> <classes8_smali>")
    c0, c6, c8 = sys.argv[1], sys.argv[2], sys.argv[3]

    replace_method(
        os.path.join(c0, "com/popcap/pvz2cthddev/AndroidGameApp.smali"),
        ".method private Device_ExitApp()V",
        """.method private Device_ExitApp()V
    .registers 2

    return-void
.end method""",
        must_contain=["Landroid/os/Process;->killProcess(I)V", "Ljava/lang/System;->exit(I)V"],
    )

    replace_method(
        os.path.join(c6, "com/taptap/sdk/kit/internal/utils/TapSignKit.smali"),
        ".method public final getSign(Landroid/content/Context;)Ljava/lang/String;",
        """.method public final getSign(Landroid/content/Context;)Ljava/lang/String;
    .registers 2

    const-string v0, "%s"
    return-object v0
.end method""" % SIGN_MD5,
    )

    replace_method(
        os.path.join(c8, "com/taptap/sdk/login/impl/data/model/LoginTypes$Companion.smali"),
        ".method public final from(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;)Lcom/taptap/sdk/login/impl/data/model/LoginTypes;",
        """.method public final from(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;)Lcom/taptap/sdk/login/impl/data/model/LoginTypes;
    .registers 4

    sget-object v0, Lcom/taptap/sdk/login/impl/data/model/LoginTypes;->WEB:Lcom/taptap/sdk/login/impl/data/model/LoginTypes;
    return-object v0
.end method""",
    )

if __name__ == "__main__":
    main()
