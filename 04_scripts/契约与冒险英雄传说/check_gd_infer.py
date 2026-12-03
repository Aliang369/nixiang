#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""GDScript 4 `var x := <expr>` 类型推断静态自检（主机无同版本引擎时用）。

背景（2026-12-03 实测）：`var id := u.get_instance_id()` 在 u 为 Variant 时
报 "Parse Error: Cannot infer the type of \"id\" variable because the value
doesn't have a set type." —— 动态调用的返回类型在编译期不可知，`:=` 推断失败，
整个脚本 parse 失败、autoload 无法实例化。

规则：右侧若含「Variant 来源」的写法，必须改显式类型。本脚本只报可疑行，
不做修复、不联网、不需要引擎；退出码 1 表示有可疑行（供 preflight/CI 用 --strict）。

用法:
    python check_gd_infer.py <file.gd> [更多 file.gd] [--strict]
"""
import re
import sys

# 右侧出现这些片段 ⇒ 返回值/元素类型在编译期可能是 Variant
SUSPECT = [
    r'\.get\(\s*["\x27]',   # dict.get("k") / obj.get("成员")
    r'\.get_instance_id\(',
    r'\bget_node_or_null\(',
    r'\.pop_back\(', r'\.pop_front\(',
    r'\[\s*[^\]]*\]',        # 下标取值 a[i]
    r'\bcallv?\(', r'\.call\(', r'\.call_deferred\(',
    r'\bget_method_list\(', r'\.get_children\(',
    r'\.get_script\(',
]
SAFE_CALLEES = {  # 返回类型在编译期确定的白名单（去掉误报）
    "FileAccess.get_file_as_string", "OS.get_user_data_dir",
    "get_tree", "str", "int", "float", "bool", "len", "abs", "min", "max",
}
DECL = re.compile(r"^\s*(?:var|const)\s+([A-Za-z_\u4e00-\u9fff][\w\u4e00-\u9fff]*)\s*:=\s*(.+?)\s*(?:#.*)?$")


def scan(path):
    hits = []
    with open(path, encoding='utf-8') as f:
        for no, line in enumerate(f, 1):
            m = DECL.match(line)
            if not m:
                continue
            name, rhs = m.group(1), m.group(2).strip()
            if rhs.startswith(('"', "'", '[', '{')) or re.fullmatch(r'-?\d+(\.\d+)?', rhs):
                continue                      # 字面量：类型确定
            if rhs in ('true', 'false', 'null'):
                continue
            if rhs.startswith('PackedInt32Array(') or rhs.startswith('PackedStringArray('):
                continue
            if any(rhs.startswith(c + '(') for c in SAFE_CALLEES):
                continue
            why = [pat for pat in SUSPECT if re.search(pat, rhs)]
            if why:
                hits.append((no, name, rhs, why))
    return hits


def main(argv):
    strict = '--strict' in argv
    files = [a for a in argv[1:] if not a.startswith('--')]
    if not files:
        raise SystemExit(__doc__)
    total = 0
    for path in files:
        hits = scan(path)
        print('== %s：%d 处可疑（共扫描 := 声明）' % (path, len(hits)))
        for no, name, rhs, why in hits:
            print('  L%-4d %-12s := %s' % (no, name, rhs[:90]))
            print('        命中规则: %s' % ', '.join(why))
        total += len(hits)
    print('合计可疑 %d 处' % total)
    if total:
        print('处置：右侧是 Variant 表达式 ⇒ 改显式类型（int/float/bool/String/Array/Dictionary/Object）。')
    return 1 if (strict and total) else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
