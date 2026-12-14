#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""跑跑卡丁车 1.48.2 定制版（ppkdc1）— classes2/classes3 等长 dex 准备。

流程：
  1. 从官方底包取 classes2.dex / classes3.dex
  2. baksmali 两棵 smali 树（--debug-info false，丢掉调试信息换填充空间）
  3. 编译 loader_src_ppkdc1/.../Cargo.java → d8 dex → baksmali → 放进 d3nd
  4. d2nd 的 WePopActivity.onCreate 开头插入
       invoke-static {p0}, Lcom/starry/magic/ppkdc1/Cargo;->bootstrap(Landroid/content/Context;)V
  5. 用 ppkdc_dex_pad.py 分别补齐到官方 usz（classes2=9,280,256 / classes3=602,064）

产物（--work 目录下）：
  p2.dex / p3.dex，长度与底包 usz 精确相等。
"""
import argparse
import os
import shutil
import struct
import subprocess
import sys
import zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
SMALI_JAR = os.path.join(ROOT, "01_tools", "smali", "smali-fat.jar")
BAKSMALI_JAR = os.path.join(ROOT, "01_tools", "smali", "baksmali-fat.jar")
CARGO_SRC = os.path.join(
    ROOT, "04_scripts", "跑跑卡丁车", "loader_src_ppkdc1",
    "com", "starry", "magic", "ppkdc1", "Cargo.java")
ANDROID_JAR = os.path.join(
    ROOT, "01_tools", "android-sdk", "platforms", "android-35", "android.jar")
DEX_PAD = os.path.join(ROOT, "04_scripts", "跑跑卡丁车", "ppkdc_dex_pad.py")

BOOTSTRAP_CALL = (
    "    invoke-static {p0}, Lcom/starry/magic/ppkdc1/Cargo;->"
    "bootstrap(Landroid/content/Context;)V")
WEPOP_SMALI = os.path.join(
    "com", "tencent", "tmgp", "WePop", "WePopActivity.smali")


def run(cmd, **kw):
    print("  $", " ".join(str(c) for c in cmd))
    r = subprocess.run(cmd, **kw)
    if r.returncode != 0:
        raise SystemExit("command failed rc=%d: %s" % (r.returncode, " ".join(cmd)))
    return r


def find_d8_jar(explicit=None):
    cands = []
    if explicit:
        cands.append(explicit)
    cands.append(os.path.join(
        ROOT, "01_tools", "android-sdk", "build-tools", "35.0.0", "lib", "d8.jar"))
    bt = os.environ.get("NIXIANG_BUILD_TOOLS") or ""
    if bt:
        cands.append(os.path.join(bt, "lib", "d8.jar"))
    la = os.environ.get("LOCALAPPDATA")
    if la:
        cands.append(os.path.join(la, "Android", "Sdk", "build-tools", "35.0.0", "lib", "d8.jar"))
    for c in cands:
        if c and os.path.isfile(c):
            return c
    raise SystemExit("d8.jar not found (use --d8-jar)")


def dex_usz(base_apk, entry):
    with zipfile.ZipFile(base_apk) as z:
        info = z.getinfo(entry)
        return info.file_size


def baksmali(dex, out_dir):
    if os.path.isdir(out_dir):
        shutil.rmtree(out_dir)
    run(["java", "-jar", BAKSMALI_JAR, "d", dex, "--debug-info", "false", "-o", out_dir])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", default=os.path.join(
        ROOT, "02_apks", "跑跑卡丁车", "跑跑卡丁车_1.48.2_vc1608_原版.apk"))
    ap.add_argument("--work", default=os.path.join(
        ROOT, "13_scratch", "ppkdc1_stage", "sig"))
    ap.add_argument("--cargo-src", default=CARGO_SRC)
    ap.add_argument("--android-jar", default=ANDROID_JAR)
    ap.add_argument("--d8-jar", default=None)
    a = ap.parse_args()

    work = os.path.abspath(a.work)
    os.makedirs(work, exist_ok=True)
    d8_jar = find_d8_jar(a.d8_jar)
    for p in (SMALI_JAR, BAKSMALI_JAR, a.android_jar, a.cargo_src, DEX_PAD):
        if not os.path.isfile(p):
            raise SystemExit("missing: " + p)
    if not os.path.isfile(a.base):
        raise SystemExit("missing base apk: " + a.base)

    # 1) official dex → work
    orig2 = os.path.join(work, "orig_classes2.dex")
    orig3 = os.path.join(work, "orig_classes3.dex")
    with zipfile.ZipFile(a.base) as z:
        open(orig2, "wb").write(z.read("classes2.dex"))
        open(orig3, "wb").write(z.read("classes3.dex"))
    usz2 = dex_usz(a.base, "classes2.dex")
    usz3 = dex_usz(a.base, "classes3.dex")
    print("[dex] official usz: classes2=%d classes3=%d" % (usz2, usz3))

    # 2) baksmali 两棵树
    d2 = os.path.join(work, "d2nd")
    d3 = os.path.join(work, "d3nd")
    baksmali(orig2, d2)
    baksmali(orig3, d3)

    # 3) Cargo.java → classes → d8 → smali → d3nd
    cargo_dir = os.path.join(work, "cargo")
    cls_dir = os.path.join(cargo_dir, "classes")
    dex_dir = os.path.join(cargo_dir, "dex")
    smali_dir = os.path.join(cargo_dir, "smali")
    for d in (cls_dir, dex_dir, smali_dir):
        if os.path.isdir(d):
            shutil.rmtree(d)
        os.makedirs(d)
    run(["javac", "-encoding", "UTF-8", "-classpath", a.android_jar,
         "-d", cls_dir, a.cargo_src])
    cls_files = []
    for dp, _, fns in os.walk(cls_dir):
        for fn in sorted(fns):
            if fn.endswith(".class"):
                cls_files.append(os.path.join(dp, fn))
    run(["java", "-cp", d8_jar, "com.android.tools.r8.D8",
         "--lib", a.android_jar, "--min-api", "21", "--output", dex_dir] + cls_files)
    cargo_dex = os.path.join(dex_dir, "classes.dex")
    run(["java", "-jar", BAKSMALI_JAR, "d", cargo_dex, "--debug-info", "false",
         "-o", smali_dir])

    src_pkg = os.path.join(smali_dir, "com", "starry", "magic", "ppkdc1")
    dst_pkg = os.path.join(d3, "com", "starry", "magic", "ppkdc1")
    if not os.path.isdir(src_pkg):
        raise SystemExit("Cargo smali output missing: " + src_pkg)
    if os.path.isdir(dst_pkg):
        shutil.rmtree(dst_pkg)
    os.makedirs(os.path.dirname(dst_pkg), exist_ok=True)
    shutil.copytree(src_pkg, dst_pkg)
    print("[dex] Cargo smali -> classes3 tree")

    # 4) WePopActivity.onCreate 首句插 bootstrap
    wepop = os.path.join(d2, WEPOP_SMALI)
    if not os.path.isfile(wepop):
        raise SystemExit("missing WePopActivity.smali: " + wepop)
    with open(wepop, "r", encoding="utf-8") as f:
        lines = f.read().splitlines()
    out = []
    in_create = False
    patched = False
    for ln in lines:
        out.append(ln)
        if ln.startswith(".method ") and " onCreate(Landroid/os/Bundle;)V" in ln:
            in_create = True
            continue
        if in_create and not patched and ln.strip().startswith(".registers "):
            out.append(BOOTSTRAP_CALL)
            patched = True
            in_create = False
    if not patched:
        raise SystemExit("WePopActivity.onCreate(.registers) patch point not found")
    with open(wepop, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")
    print("[dex] patched WePopActivity.onCreate → Cargo.bootstrap")

    # 5) 汇编并精确补齐（pad 类名各树不同，避免重复类）
    p2 = os.path.join(work, "p2.dex")
    p3 = os.path.join(work, "p3.dex")
    run([sys.executable, DEX_PAD, "--tree", d2, "--target-size", str(usz2),
         "--pad-class", "com/starry/ppkdcpad/Pad2", "--out", p2])
    run([sys.executable, DEX_PAD, "--tree", d3, "--target-size", str(usz3),
         "--pad-class", "com/starry/ppkdcpad/Pad3", "--out", p3])

    for path, want in ((p2, usz2), (p3, usz3)):
        sz = os.path.getsize(path)
        if sz != want:
            raise SystemExit("%s size %d != %d" % (path, sz, want))
        with open(path, "rb") as f:
            if f.read(4) != b"dex\n":
                raise SystemExit("not dex: " + path)
        print("[dex] %s = %d B ok" % (os.path.basename(path), sz))
    print("[dex] done")


if __name__ == "__main__":
    main()
