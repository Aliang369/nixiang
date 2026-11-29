#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""从 mfql_patch_js.py 生成 Games/MfqlJsPatch.h（native 内存补丁用的 C++ 常量）。

为什么要有这一步：JS 补丁规则只有一份真源（mfql_patch_js.py），
native 侧要在 evalString hook 里用同一套锚点/插入串。手工抄会漂移，
所以 C++ 头文件一律由本脚本生成，改 JS 补丁后必须重跑。

用法:
    python 04_scripts/魔法奇录/mfql_gen_js_patch_header.py
判据:
    生成内容与 mfql_patch_js.py 的 PREFIX/PATCHES 逐字节一致；
    raw string 分隔符不冲突；文件写出后打印 sha256。
"""
import hashlib
import importlib.util
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
SRC = os.path.join(HERE, "mfql_patch_js.py")
OUT = os.path.join(ROOT, "mod菜单", "starry-mod-menu", "app", "src", "main", "jni", "Games", "MfqlJsPatch.h")


def cpp_raw(s, tag):
    if (")" + tag + '"') in s:
        raise SystemExit("[gen] raw 分隔符冲突: %s" % tag)
    return 'R"%s(%s)%s"' % (tag, s, tag)


def main() -> int:
    spec = importlib.util.spec_from_file_location("mfql_patch_js", SRC)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)

    parts = []
    parts.append("/* 由 04_scripts/魔法奇录/mfql_gen_js_patch_header.py 自动生成，勿手改 */")
    parts.append("#ifndef MFQL_JS_PATCH_H")
    parts.append("#define MFQL_JS_PATCH_H")
    parts.append("")
    parts.append("static const char* kMfqlJsPrefix = " + cpp_raw(mod.PREFIX, "MFQLJS") + ";")
    parts.append("")
    parts.append("struct MfqlJsPatch { const char* name; const char* anchor; const char* insert; bool optional; };")
    parts.append("static const MfqlJsPatch kMfqlJsPatches[] = {")
    for p in mod.PATCHES:
        parts.append("    { %s, %s, %s, %s }," % (
            cpp_raw(p["name"], "MFQLA"),
            cpp_raw(p["anchor"], "MFQLB"),
            cpp_raw(p["insert"], "MFQLC"),
            "true" if p.get("optional") else "false"))
    parts.append("};")
    parts.append("static const int kMfqlJsPatchCount = %d;" % len(mod.PATCHES))
    parts.append("")
    parts.append("#endif  // MFQL_JS_PATCH_H")
    text = "\n".join(parts) + "\n"

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    b = text.encode("utf-8")
    print("[gen] wrote %s" % OUT)
    print("[gen] size %d B sha256 %s" % (len(b), hashlib.sha256(b).hexdigest()))
    print("[gen] patches %d (%s)" % (len(mod.PATCHES), ", ".join(p["name"] for p in mod.PATCHES)))
    print("[gen] PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
