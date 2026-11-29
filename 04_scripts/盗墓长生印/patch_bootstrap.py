#!/usr/bin/env python3
# 在 AppActivity.onCreate 首行插入 com.starry.boot.Strap.go(this)（幂等）
import sys, os
p = sys.argv[1]
t = open(p, encoding="utf-8").read()
if "Lcom/starry/boot/Strap;->go" in t:
    print("already patched"); raise SystemExit(0)
sig = ".method protected onCreate(Landroid/os/Bundle;)V"
i = t.find(sig)
if i < 0: raise SystemExit("onCreate not found")
r = t.find(".registers", i)
nl = t.find("\n", r)
t = t[:nl+1] + "\n    invoke-static {p0}, Lcom/starry/boot/Strap;->go(Landroid/content/Context;)V\n" + t[nl+1:]
open(p, "w", encoding="utf-8").write(t)
print("bootstrap injected:", p)
