#!/usr/bin/env bash
# 爆裂防线 1.03.02 新菜单 blfx 正式包机器门禁（只校验，不改 APK）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python3}"
APK="$NIXIANG/08_output/爆裂防线/爆裂防线_1.03.02_blfx-releaseSigned.apk"
BASE="$NIXIANG/02_apks/爆裂防线.apk"
BLFX="$NIXIANG/mod-menu/mod-menu-games/blfx"
CPP="$BLFX/native/BlfxMod.cpp"
for f in "$APK" "$BASE" "$CPP"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
w() { cygpath -m "$1"; }

echo "[gate 1/9] check_release_apk"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game 爆裂防线 --expect-vn 1.03.02 --expect-vc 10302 --require-aapt2

echo "[gate 2/9] 正式包源码清洁"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CPP"
"$PY" - "$(w "$BLFX/build/payload/libblfx_hook.so")" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
for bad in (b'blfx_probe.txt', b'blfx_diag', b'lsmem'):
    if bad in b:
        raise SystemExit('release hook contains diagnostic marker: %r' % bad)
print('release hook binary clean: no legacy probe files')
PY

echo "[gate 3/9] 旧框架隔离检查"
bash "$NIXIANG/04_scripts/_common/check_framework_isolation.sh"

echo "[gate 4/9] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" \
  --apk "$APK" --base-apk "$BASE" --game 爆裂防线 \
  --needle 'BlfxInitProvider' --needle 'BlfxPayloadLoader' --needle 'BlfxHooks' \
  --needle '36dd267f3795083800ebc2f28a90a530' --needle 'TapSignKit'

echo "[gate 5/9] zipalign + apksigner"
"$NIXIANG_ZIPALIGN" -c -p 4 "$APK" >/dev/null || "$NIXIANG_ZIPALIGN" -c -v 4 "$APK" >/dev/null
echo "  zipalign 4 PASS"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 23 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n "1,14p"

echo "[gate 6/9] Guard schema2 release verify + XGYX verify"
"$PY" "$(w "$NIXIANG/mod-menu/tools/guard_build.py")" verify \
  --apk "$(w "$APK")" --game-dir "$(w "$BLFX")" --game-id blfx --package com.muyegame.blfx \
  --release --apksigner "$(w "$NIXIANG_APKSIGNER")"
"$PY" "$(w "$NIXIANG/mod-menu/tools/xgyx_tool.py")" verify "$(w "$APK")" --id XGYX

echo "[gate 7/9] 结构与私有隔离：官方核心零改动 + 模板五 tab + 功能点名单 1:1"
"$PY" - "$(w "$BASE")" "$(w "$APK")" "$(w "$BLFX")" "$(w "$NIXIANG/10_docs/爆裂防线/blfx_menu_template.json")" <<'PY'
import sys, zipfile, hashlib, re, json
base, apk, blfx, tpl_json = sys.argv[1:5]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(apk)
sig = lambda n: n.startswith('META-INF/')
replaced = {'AndroidManifest.xml', 'classes.dex'}
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n in replaced:
        continue
    if n not in zf.namelist():
        raise SystemExit('missing base entry: ' + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest():
        raise SystemExit('changed: ' + n)
    unchanged += 1
extra = {n for n in set(zf.namelist()) - set(zb.namelist()) if not sig(n)}
dex_added = {n for n in extra if n.startswith('classes') and n.endswith('.dex')}
expected_non_dex = {'lib/arm64-v8a/libstarryguard.so', 'assets/starry_guard_pin.json'}
if len(dex_added) != 2 or (extra - dex_added) != expected_non_dex:
    raise SystemExit('unexpected added set: %r' % sorted(extra))
for crit in ('lib/arm64-v8a/libil2cpp.so', 'assets/bin/Data/Managed/Metadata/global-metadata.dat', 'classes2.dex', 'resources.arsc'):
    if hashlib.sha256(zb.read(crit)).digest() != hashlib.sha256(zf.read(crit)).digest():
        raise SystemExit('critical official entry changed: ' + crit)
boot = [n for n in dex_added if b'BlfxInitProvider' in zf.read(n)]
killer = [n for n in dex_added if b'Lbin/mt/signature/KillerApplication193;' in zf.read(n)]
assert len(boot) == 1 and len(killer) == 1 and boot != killer, 'boot/killer dex slot ambiguity'
cb = zf.read(boot[0])
for bad in (b'StarryInitProvider', b'SignSpoof', b'libstarry_magic'):
    assert bad not in cb, 'bootstrap has forbidden %r' % bad

# 菜单清单点名单核对：源码侧 + 打包进 XGYX 的 menu.apk 内 dex 双侧核对
cat_src = open(blfx + '/host/src/main/java/com/starry/menu/host/StarlightCatalog.java', encoding='utf-8').read()
ids = re.findall(r'MenuItem\.builder\("([^"]+)"', cat_src)
assert ids == ['combat.damageMultiplier', 'combat.invincible', 'combat.battleSpeed'], 'gameplay item ids mismatch: %r' % ids
assert cat_src.count('MenuItem.builder(') == 3, 'extra MenuItem.builder entries found'
for tab in ('GAMEPLAY', 'WORKSHOP', 'ACCOUNT', 'PREFERENCES', 'TERMS'):
    assert 'MenuTabIds.' + tab in cat_src, 'missing template tab ' + tab
assert 'MenuManifest(1, "blfx"' in cat_src, 'gameId != blfx'
tpl = json.load(open(tpl_json, encoding='utf-8'))
names = [f['name'] for f in tpl['features']]
assert tpl['template_id'] == 'blfx' and tpl['package'] == 'com.muyegame.blfx'
assert names == ['伤害倍率', '无敌', '战斗加速'], 'menu_template.json feature names mismatch: %r' % names
str_src = open(blfx + '/host/src/main/res/values/strings.xml', encoding='utf-8').read()
for label in names:
    assert ('>' + label + '</string>') in str_src, 'label missing in strings.xml: ' + label
menu_apk = blfx + '/build/payload/menu.apk'
with zipfile.ZipFile(menu_apk) as zm:
    mdex = zm.read('classes.dex')
for i in ids:
    assert i.encode() in mdex, 'menu.apk dex missing item id ' + i
assert b'blfx' in mdex
print('structure + catalog PASS: unchanged=%d gameplay_ids=%s tabs=5 labels=%s' % (unchanged, ids, names))
PY

echo "[gate 8/9] 私有 hook 标识/导出"
"$PY" - "$(w "$BLFX/build/payload/libblfx_hook.so")" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
assert b'[blfx]' in b and b'BlfxHooks_nativeSync' in b and b'JNI_OnLoad' in b
for bad in (b'[Cyhdxy]', b'[Gyzw]', b'[nhsy2]', b'[Byzc]', b'[Wlda]'):
    assert bad not in b, b
print('hook identity PASS: [blfx] + BlfxHooks_nativeSync + JNI_OnLoad')
PY

echo "[gate 9/9] 模板零改动 + 本游戏私有脚本不触碰其他游戏目录"
git -C "$NIXIANG" diff --exit-code HEAD -- \
  mod-menu/app mod-menu/menu-model mod-menu/menu-ui mod-menu/tools mod-menu/bootstrap-shared mod-menu/guard \
  mod-menu/build.gradle mod-menu/settings.gradle mod-menu/gradle.properties
"$PY" - "$(w "$NIXIANG")" <<'PY'
import sys, json, hashlib, pathlib
root = pathlib.Path(sys.argv[1])
mm = root / 'mod-menu'
blfx = mm / 'mod-menu-games/blfx'
# 1) 私有构建脚本静态审计：不得引用/写入其它 mod-menu-games/<other> 私有目录，也不得经 ../ 逃逸
import re
for s in list((blfx / 'scripts').glob('*.sh')) + list((blfx / 'scripts').glob('*.py')):
    txt = s.read_text(encoding='utf-8')
    for m in re.findall(r'mod-menu-games/([A-Za-z0-9_\-]+)', txt):
        assert m == 'blfx', 'private script %s references other game dir %s' % (s.name, m)
    assert '..' + '/..' + '/' + 'mod-menu-games' not in txt, 'path escape in ' + s.name
# 2) 共享模板逐文件 sha256 对开工基线零改动（即使其它会话并行改它们各自私有目录也不受影响）
if (root / '13_scratch/blfx/template_baseline.json').is_file():
    base = json.loads((root / '13_scratch/blfx/template_baseline.json').read_text(encoding='utf-8'))
    bad = []
    for rel, want in base['template_files'].items():
        f = mm / rel
        if not f.is_file() or hashlib.sha256(f.read_bytes()).hexdigest() != want:
            bad.append(rel)
    assert not bad, 'shared template files changed vs baseline: %r' % bad
    print('template baseline PASS: %d shared template files identical' % len(base['template_files']))
print('private isolation PASS: blfx scripts reference only mod-menu-games/blfx')
PY
echo "[gate] ALL PASS"
