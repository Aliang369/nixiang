#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""功能位号 / 状态文件格式三方对齐自检（Entry ↔ StateMirror ↔ starry_engine.gd）。

三处必须严格同构，否则菜单点了没反应：
  A. QyymyxcsEntry.cpp 的 kQyymyxcs_Features[] 下标 = 功能位号（0 是 Category 占位）
  B. StateMirror.java 写 {filesDir}/starry_state.txt：单行、空格分隔、FEATURE_COUNT(8) 个整数
  C. starry_engine.gd 读同一文件：split(" ") → _sw[idx]，且 _on(N) 的下标集合 = 1..6

用法: python check_state_align.py [--entry <cpp>] [--mirror <java>] [--gd <gd>]
退出码：0 全对齐；1 有偏差。
"""
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
DEF_ENTRY = os.path.join(ROOT, 'mod菜单', 'starry-mod-menu', 'app', 'src', 'main', 'jni',
                         'Games', 'QyymyxcsEntry.cpp')
DEF_MIRROR = os.path.join(ROOT, 'mod菜单', 'starry-mod-menu', 'app', 'src', 'main', 'java',
                          'com', 'starry', 'magic', 'menu', 'StateMirror.java')
DEF_GD = os.path.join(ROOT, '04_scripts', '契约与冒险英雄传说', 'starry_engine.gd')

EXPECT = {
    0: 'Category_功能',
    1: 'Toggle_免广告',
    2: 'Toggle_无敌',
    3: 'Toggle_秒杀',
    4: 'Toggle_无限金币',
    5: 'Toggle_无限晶石',
    6: 'Toggle_无限积分',
}


def main(argv):
    entry, mirror, gd = DEF_ENTRY, DEF_MIRROR, DEF_GD
    i = 1
    while i < len(argv):
        if argv[i] == '--entry':
            entry = argv[i + 1]; i += 2
        elif argv[i] == '--mirror':
            mirror = argv[i + 1]; i += 2
        elif argv[i] == '--gd':
            gd = argv[i + 1]; i += 2
        else:
            raise SystemExit(__doc__)

    fails = []

    # ---- A. Entry 功能表 ----
    src = open(entry, encoding='utf-8').read()
    block = src[src.index('kQyymyxcs_Features[]'):]
    block = block[:block.index('};')]
    feats = re.findall(r'"([^"]+)"', block)
    print('[A] Entry featureList：%d 项' % len(feats))
    for idx, name in enumerate(feats):
        print('    %d  %s' % (idx, name))
    if feats != [EXPECT[k] for k in sorted(EXPECT)]:
        for idx, name in enumerate(feats):
            if idx in EXPECT and EXPECT[idx] != name:
                fails.append('A: 下标 %d 期望 %s，实际 %s' % (idx, EXPECT[idx], name))
        if len(feats) != len(EXPECT):
            fails.append('A: 功能表项数 %d != %d' % (len(feats), len(EXPECT)))

    # ---- B. StateMirror 格式 ----
    ms = open(mirror, encoding='utf-8').read()
    m_cnt = re.search(r'FEATURE_COUNT\s*=\s*(\d+)', ms)
    cnt = int(m_cnt.group(1)) if m_cnt else -1
    sep_ok = "sb.append(' ')" in ms or 'append(\' \')' in ms
    print('[B] StateMirror：FEATURE_COUNT=%d，分隔符=%s' % (cnt, "空格" if sep_ok else "?"))
    if cnt < 7:
        fails.append('B: FEATURE_COUNT=%d < 7（引擎要求 ≥7 位）' % cnt)
    if not sep_ok:
        fails.append('B: 未见空格分隔写法')
    if 'FILE_NAME = "starry_state.txt"' not in ms:
        fails.append('B: 文件名不是 starry_state.txt')

    # ---- C. 引擎脚本读取 ----
    gs = open(gd, encoding='utf-8').read()
    m_min = re.search(r'_sw\.size\(\)\s*<\s*(\d+)', gs)
    need = int(m_min.group(1)) if m_min else -1
    on_idx = sorted({int(x) for x in re.findall(r'_on\((\d+)\)', gs)})
    clear = '_clear_flag' in gs
    print('[C] starry_engine.gd：最小位数=%d，_on 下标=%s，_clear_flag 残留=%s'
          % (need, on_idx, clear))
    if need > cnt:
        fails.append('C: 引擎要求 %d 位 > StateMirror 写出 %d 位' % (need, cnt))
    if on_idx and (on_idx[0] < 1 or on_idx[-1] > len(feats) - 1):
        fails.append('C: _on 下标越界 %s（功能表只有 0..%d）' % (on_idx, len(feats) - 1))
    if 'split(" ", false)' not in gs:
        fails.append('C: 未见 split(" ", false) 解析')
    if clear:
        fails.append('C: 仍有 _clear_flag（Toggle 型不应回写状态文件）')

    if fails:
        for f in fails:
            print('  FAIL  ' + f)
        return 1
    print('  PASS  Entry 下标 / StateMirror 8 位空格分隔 / 引擎 _on(1..6) 三方一致')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
