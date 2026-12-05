#!/usr/bin/env python3
"""PVZ2 4.3.0 TapTap static patch.

Inputs are full smali roots produced from official classes7.dex and classes8.dex:
  classes7: com/taptap/sdk/kit/internal/utils/TapSignKit.smali
  classes8: com/taptap/sdk/login/impl/data/model/LoginTypes$Companion.smali
"""
import os
import sys

SIGN_MD5 = "490eb8f6e7d146a1763b455ebbcc0fd9"


def fail(msg):
    raise SystemExit("ERROR: " + msg)


def patch_method(path, signature, body):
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
    patched = text[:start] + body.strip() + text[end:]
    open(path, "w", encoding="utf-8").write(patched)
    print("[patch]", path)


def main():
    if len(sys.argv) != 3:
        fail("usage: patch_zwdzjs2_tapsdk.py <classes7_smali> <classes8_smali>")
    c7, c8 = sys.argv[1], sys.argv[2]

    patch_method(
        os.path.join(c7, "com/taptap/sdk/kit/internal/utils/TapSignKit.smali"),
        ".method public final getSign(Landroid/content/Context;)Ljava/lang/String;",
        """.method public final getSign(Landroid/content/Context;)Ljava/lang/String;
    .registers 2

    const-string v0, "%s"
    return-object v0
.end method""" % SIGN_MD5,
    )

    patch_method(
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
