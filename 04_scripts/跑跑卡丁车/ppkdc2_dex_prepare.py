#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""跑跑卡丁车 1.48.2 定制2（ppkdc2）— classes2/classes3 等长 dex 准备。

流程：
  1. 从官方底包取 classes2.dex / classes3.dex
  2. baksmali 两棵 smali 树（--debug-info false，丢掉调试信息换填充空间）
  3. 复制 mod-menu 私有 bootstrap 的 smali 树（GuardBoot/GuardEd25519/Ppkdc2PayloadLoader 等）→ 放进 d3nd
  4. d2nd 的 WePopActivity.onCreate 开头插入
       invoke-static {p0}, Lcom/starry/magic/ppkdc2/Ppkdc2PayloadLoader;->start(Landroid/content/Context;)V
  5. 用 ppkdc_dex_pad.py 分别补齐到官方 usz（classes2=9,280,256 / classes3=602,064）

产物（--work 目录下）：
  p2.dex / p3.dex，长度与底包 usz 精确相等。
"""
import argparse
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import zipfile
import zlib

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
SMALI_JAR = os.path.join(ROOT, "01_tools", "smali", "smali-fat.jar")
BAKSMALI_JAR = os.path.join(ROOT, "01_tools", "smali", "baksmali-fat.jar")
ANDROID_JAR = os.path.join(
    ROOT, "01_tools", "android-sdk", "platforms", "android-35", "android.jar")
DEX_PAD = os.path.join(ROOT, "04_scripts", "跑跑卡丁车", "ppkdc_dex_pad.py")

BOOTSTRAP_CALL = (
    "    invoke-static {p0}, Lcom/starry/magic/ppkdc2/Ppkdc2PayloadLoader;->"
    "start(Landroid/content/Context;)V")
WEPOP_SMALI = os.path.join(
    "com", "tencent", "tmgp", "WePop", "WePopActivity.smali")




def deflate_to_exact(buf, target):
    best = None
    for level in range(9, 0, -1):
        for strat in (zlib.Z_DEFAULT_STRATEGY, zlib.Z_FIXED, zlib.Z_RLE, zlib.Z_HUFFMAN_ONLY):
            for ml in (9, 8):
                co = zlib.compressobj(level, zlib.DEFLATED, -15, ml, strat)
                s = co.compress(buf) + co.flush(zlib.Z_SYNC_FLUSH)
                r = target - len(s)
                if r >= 5 and r % 5 == 0:
                    return (s + b"\x00\x00\x00\xff\xff" * (r // 5))[:-5] + b"\x01\x00\x00\xff\xff"
                if best is None or (0 <= target - len(s) < target - len(best[1])):
                    best = (level, s)
    return None


def quick_fit(buf, target):
    co = zlib.compressobj(9, zlib.DEFLATED, -15, 9, zlib.Z_DEFAULT_STRATEGY)
    s = co.compress(buf) + co.flush(zlib.Z_SYNC_FLUSH)
    r = target - len(s)
    return r >= 5 and r % 5 == 0


def tune_pad(path, target):
    data = bytearray(open(path, "rb").read())
    ms = list(re.finditer(rb"A{100,}", bytes(data)))
    if not ms:
        return False
    m = max(ms, key=lambda x: x.end() - x.start())
    start, n = m.start(), m.end() - m.start()
    print("[dex] tune pad %s run=%d target_csz=%d" % (os.path.basename(path), n, target))
    for nb in range(0, n + 1):
        body = b"A" * (n // 2) + b"B" * nb + b"A" * (n - n // 2 - nb)
        cand = bytearray(data)
        cand[start:start + n] = body
        cand[12:32] = hashlib.sha1(cand[32:]).digest()
        struct.pack_into("<I", cand, 8, zlib.adler32(cand[12:]) & 0xffffffff)
        if quick_fit(cand, target):
            comp = deflate_to_exact(cand, target)
            if comp is not None and len(comp) == target and zlib.decompress(comp, -15) == bytes(cand):
                open(path, "wb").write(cand)
                print("[dex] pad tuned nb=%d -> compressed %d" % (nb, target))
                return True
    return False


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
    ap.add_argument("--bootstrap-smali", required=True)
    ap.add_argument("--android-jar", default=ANDROID_JAR)
    ap.add_argument("--d8-jar", default=None)
    a = ap.parse_args()

    work = os.path.abspath(a.work)
    os.makedirs(work, exist_ok=True)
    d8_jar = find_d8_jar(a.d8_jar)
    for p in (SMALI_JAR, BAKSMALI_JAR, a.android_jar, DEX_PAD):
        if not os.path.isfile(p):
            raise SystemExit("missing: " + p)
    if not os.path.isdir(a.bootstrap_smali):
        raise SystemExit("missing bootstrap smali dir: " + a.bootstrap_smali)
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
    with zipfile.ZipFile(a.base) as z:
        csz2 = z.getinfo("classes2.dex").compress_size
        csz3 = z.getinfo("classes3.dex").compress_size
    print("[dex] official usz/csz: classes2=%d/%d classes3=%d/%d" % (usz2, csz2, usz3, csz3))

    # 2) baksmali 两棵树
    d2 = os.path.join(work, "d2nd")
    d3 = os.path.join(work, "d3nd")
    baksmali(orig2, d2)
    baksmali(orig3, d3)

    # 3) bootstrap smali → d3nd
    bs = os.path.abspath(a.bootstrap_smali)
    if not os.path.isdir(bs):
        raise SystemExit("missing bootstrap smali dir: " + bs)
    copied = 0
    for dp, _dn, fns in os.walk(bs):
        for fn in fns:
            if not fn.endswith(".smali"): continue
            src = os.path.join(dp, fn)
            rel = os.path.relpath(src, bs)
            dstp = os.path.join(d3, rel)
            if os.path.exists(dstp): raise SystemExit("bootstrap smali conflict: " + rel)
            os.makedirs(os.path.dirname(dstp), exist_ok=True)
            shutil.copyfile(src, dstp); copied += 1
    print("[dex] bootstrap smali files -> classes3 tree: %d" % copied)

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
    print("[dex] patched WePopActivity.onCreate → Ppkdc2PayloadLoader.start")

    # 5) 汇编并精确补齐（pad 类名各树不同，避免重复类）
    p2 = os.path.join(work, "p2.dex")
    p3 = os.path.join(work, "p3.dex")
    run([sys.executable, DEX_PAD, "--tree", d2, "--target-size", str(usz2),
         "--pad-class", "com/starry/ppkdc2pad/Pad2", "--out", p2])
    run([sys.executable, DEX_PAD, "--tree", d3, "--target-size", str(usz3),
         "--pad-class", "com/starry/ppkdc2pad/Pad3", "--out", p3])

    for path, want, csz in ((p2, usz2, csz2), (p3, usz3, csz3)):
        sz = os.path.getsize(path)
        if sz != want:
            raise SystemExit("%s size %d != %d" % (path, sz, want))
        with open(path, "rb") as f:
            if f.read(4) != b"dex\n":
                raise SystemExit("not dex: " + path)
        buf = open(path, "rb").read()
        if deflate_to_exact(buf, csz) is None:
            if not tune_pad(path, csz):
                raise SystemExit("no deflate padding fit for " + os.path.basename(path))
        print("[dex] %s = %d B ok (csz=%d)" % (os.path.basename(path), sz, csz))
    print("[dex] done")


if __name__ == "__main__":
    main()