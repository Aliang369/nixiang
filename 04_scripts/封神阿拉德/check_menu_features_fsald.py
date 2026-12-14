#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""封神阿拉德 菜单/枚举/模板三方一致性自检（只读）。exit0=一致；非0=不一致。
用法: python3 04_scripts/封神阿拉德/check_menu_features_fsald.py
"""
import json, re, sys

ROOT = r'E:/nixiang'
ENTRY = ROOT + r'/mod菜单/starry-mod-menu/app/src/main/jni/Games/FsaldEntry.cpp'
MODH  = ROOT + r'/mod菜单/starry-mod-menu/app/src/main/jni/Games/FsaldMod.h'
TPL   = ROOT + r'/10_docs/封神阿拉德/fsald_menu_template.json'

def fail(msg):
    print('FAIL', msg); sys.exit(1)

entry = open(ENTRY, encoding='utf-8').read()
m = re.search(r'static const char\* kFsald_Features\[\] = \{(.*?)\};', entry, re.S)
if not m: fail('featureList not found')
items = re.findall(r'"([^"]+)"', m.group(1))
if items[0] != 'Category_战斗': fail('index0 not Category_战斗: ' + items[0])
if items[1] != 'Toggle_无敌': fail('index1 != Toggle_无敌: ' + items[1])
if items[2] != 'Toggle_无限技能': fail('index2 != Toggle_无限技能: ' + items[2])
sb = items[3].split('_')
if items[3] != 'SeekBar_伤害倍率_1_100_1' or sb[0] != 'SeekBar' or sb[1] != '伤害倍率':
    fail('index3 seekbar: ' + items[3])
if (sb[2], sb[3], sb[4]) != ('1', '100', '1'): fail('seekbar min/max/default: ' + items[3])

modh = open(MODH, encoding='utf-8').read()
em = re.search(r'enum FsaldFeat : int \{(.*?)\};', modh, re.S)
if not em: fail('enum not found')
pairs = re.findall(r'(FSALD_FEAT_\w+) = (\d+)', em.group(1))
enum = {name: int(v) for name, v in pairs}
if enum.get('FSALD_FEAT_INV') != 1: fail('enum INV != 1')
if enum.get('FSALD_FEAT_INF_SKILL') != 2: fail('enum INF_SKILL != 2')
if enum.get('FSALD_FEAT_DMG') != 3: fail('enum DMG != 3')

d = json.load(open(TPL, encoding='utf-8'))
if set(d) != {'template_id','name','package','source','features'}: fail('template keys: ' + str(sorted(d)))
if d['template_id'] != 'fsald': fail('template_id')
if d['package'] != 'com.achao.ald.dev': fail('package')
if not all(set(x) == {'feat_num','name'} for x in d['features']): fail('feature keys')
want = {1: '无敌', 2: '无限技能', 3: '伤害倍率'}
got = {x['feat_num']: x['name'] for x in d['features']}
if got != want: fail('template feat map: ' + str(got))
# SeekBar 默认值 = 倍率中性 1（模板只写纯名，这里对照 Entry 默认）
if sb[4] != '1': fail('neutral default')
print('OK fsald menu/enum/template aligned; neutral mult=1; defaults all-off')
