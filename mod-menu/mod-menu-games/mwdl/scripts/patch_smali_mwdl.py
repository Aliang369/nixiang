#!/usr/bin/env python3
"""迷雾大陆 classes4.dex 补丁：只保留 TapTap 旧 SDK 强制 Web 登录这一处静态门控。"""
import re
import sys
from pathlib import Path

FORCE_WEB = '''.method public authorize(Lcom/taptap/sdk/LoginRequest;)V
    .locals 1
    .param p1, "request"    # Lcom/taptap/sdk/LoginRequest;

    # starry: force WebLogin — 禁止跳转 TapTap 客户端 SSO
    new-instance v0, Landroid/content/ActivityNotFoundException;

    const-string p1, "starry_force_web_login"

    invoke-direct {v0, p1}, Landroid/content/ActivityNotFoundException;-><init>(Ljava/lang/String;)V

    throw v0
.end method'''

def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: patch_smali_mwdl.py <smali_c4>")
    ah = Path(sys.argv[1]) / "com/taptap/sdk/ui/ActivityHandler.smali"
    t = ah.read_text(encoding="utf-8")
    if "starry_force_web_login" in t:
        print("  ActivityHandler.authorize already patched")
        return
    t2, n = re.subn(
        r"\.method public authorize\(Lcom/taptap/sdk/LoginRequest;\)V[\s\S]*?\.end method",
        lambda _m: FORCE_WEB, t, count=1)
    if n != 1:
        raise SystemExit("ActivityHandler.authorize patch failed: count=%d" % n)
    ah.write_text(t2, encoding="utf-8", newline="\n")
    print("  ActivityHandler.authorize -> force WebLogin")

if __name__ == "__main__":
    main()
