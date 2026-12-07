#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""把星光菜单 dex 合进 classes3.dex（4.26 反安装包特征方案）。

4.26 的 Main._采集安卓安装包特征 会检查 APK 内 classes4.dex 的 SHA-256；
直接新增 classes4.dex 会被判定为破解版。菜单 dex 只有 2,739 个方法引用，
与 classes3.dex 的 57,569 合并后 59,708，低于 65,536 上限，因此直接并入
classes3.dex，APK 内不出现 classes4.dex。

用法:
    python qy426_merge_menu_dex.py --patched-dex classes3_patched.dex \
        --menu-dex classes4.dex --out classes3_merged.dex [--work 13_scratch/qy426_merge]
"""
import argparse
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SMALI = ROOT / "01_tools" / "smali" / "smali-fat.jar"
BAKSMALI = ROOT / "01_tools" / "smali" / "baksmali-fat.jar"


def find_java():
    cand = [os.environ.get("JAVA_BIN", ""), shutil.which("java") or ""]
    j17 = os.environ.get("NIXIANG_JAVA17", "")
    if j17:
        cand += [str(Path(j17) / "bin" / "java.exe"), str(Path(j17) / "bin" / "java")]
    for c in cand:
        if c and Path(c).is_file():
            return c
    raise SystemExit("找不到 java（设置 JAVA_BIN 或 NIXIANG_JAVA17）")


def dex_counts(path):
    b = Path(path).read_bytes()[:112]
    if b[:4] != b"dex\n":
        raise SystemExit("%s 不是 dex" % path)
    return struct.unpack_from("<I", b, 88)[0], struct.unpack_from("<I", b, 96)[0]


def run(java, jar, *args):
    r = subprocess.run([java, "-Xmx4g", "-jar", str(jar)] + list(args),
                       capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout[-3000:] + "\n" + r.stderr[-3000:] + "\n")
        raise SystemExit("java -jar %s %s 失败" % (jar.name, args[0]))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--patched-dex", required=True)
    ap.add_argument("--menu-dex", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--work", default=str(ROOT / "13_scratch" / "qy426_merge"))
    a = ap.parse_args()
    java = find_java()
    work = Path(a.work) / ("run_%d" % os.getpid())
    main_smali = work / "main_smali"
    menu_smali = work / "menu_smali"
    work.mkdir(parents=True, exist_ok=True)
    print("  baksmali classes3 …")
    run(java, BAKSMALI, "d", a.patched_dex, "-o", str(main_smali))
    print("  baksmali menu dex …")
    run(java, BAKSMALI, "d", a.menu_dex, "-o", str(menu_smali))
    shutil.copytree(menu_smali, main_smali, dirs_exist_ok=True)
    print("  smali merge …")
    run(java, SMALI, "a", str(main_smali), "-o", a.out)
    m_methods, m_classes = dex_counts(a.menu_dex)
    p_methods, p_classes = dex_counts(a.patched_dex)
    o_methods, o_classes = dex_counts(a.out)
    if o_methods > 65535:
        raise SystemExit("合并后 method_ids=%d 超过 65536" % o_methods)
    print("  PASS  classes3 %d 方法 + 菜单 %d 方法 → %d 方法（上限 65536）；类 %d+%d→%d"
          % (p_methods, m_methods, o_methods, p_classes, m_classes, o_classes))
    print("  out = %s (%d B)" % (a.out, Path(a.out).stat().st_size))


if __name__ == "__main__":
    main()
