#!/usr/bin/env bash
# 绿梦 1.2.4 lmskzs：装机前/交付前机器门禁汇总（只校验，不改 APK）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
APK="$NIXIANG/08_output/绿梦/绿梦_1.2.4_lmskzs-releaseSigned.apk"
BASE="$NIXIANG/02_apks/绿梦/绿梦_1.2.4_taptap_official.apk"
LMSKZS="$NIXIANG/mod-menu/mod-menu-games/lmskzs"
HOOK="$LMSKZS/build/payload/liblmskzs_hook.so"
for f in "$APK" "$BASE" "$HOOK"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
echo "[gate 1/9] release 包（禁用串、debuggable、版本一致性）"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game 绿梦 --expect-vn 1.2.4 --expect-vc 13066 --require-aapt2
echo "[gate 2/9] 正式包源码清洁"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" \
  --cpp "$LMSKZS/native/LmskzsBridge.cpp" --cpp "$LMSKZS/native/LvmengMod.cpp" --cpp "$LMSKZS/native/LvmengBattle.cpp" \
  --cpp "$LMSKZS/native/LvmengCage.cpp" --cpp "$LMSKZS/native/LvmengSeccomp.cpp"
echo "[gate 3/9] 共享旧框架隔离"
bash "$NIXIANG/04_scripts/_common/check_framework_isolation.sh"
echo "[gate 4/9] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" --game 绿梦
echo "[gate 5/9] zipalign + apksigner"
"$NIXIANG_ZIPALIGN" -c -v 4 "$APK" >/dev/null
echo "  zipalign 4 PASS"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 24 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n "1,14p"
echo "[gate 6/9] Guard schema2 release verify"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$LMSKZS" --game-id lmskzs --package com.zhuziplay.lvmengnew.op --release --apksigner "$NIXIANG_APKSIGNER"
echo "[gate 7/9] 结构断言：官方未改条目 + 2 替换 + 4 新增 + TapTap 静态补丁"
"$NIXIANG_PYTHON" - "$BASE" "$APK" <<'PY'
import sys, zipfile, hashlib, re
zb, zf = zipfile.ZipFile(sys.argv[1]), zipfile.ZipFile(sys.argv[2])
sig = lambda n: bool(re.match(r'^META-INF/(?:MANIFEST\.MF|.*\.(?:SF|RSA|DSA|EC))$', n, re.I))
replaced = {'AndroidManifest.xml', 'classes2.dex'}
added = {'classes4.dex', 'lib/arm64-v8a/libstarryguard.so', 'assets/starry_guard_pin.json', 'assets/lvmeng/fg_orig.apk'}
def esha(z, n):
    h = hashlib.sha256()
    with z.open(n) as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n in replaced: continue
    if n not in zf.namelist(): raise SystemExit('missing entry: ' + n)
    if esha(zb, n) != esha(zf, n): raise SystemExit('changed: ' + n)
    unchanged += 1
extra = {n for n in set(zf.namelist()) - set(zb.namelist()) if not sig(n)}
if extra != added: raise SystemExit('unexpected added entries: %r' % sorted(extra))
for n in ('lib/arm64-v8a/libil2cpp.so', 'assets/bin/Data/Managed/Metadata/global-metadata.dat', 'resources.arsc', 'lib/arm64-v8a/libunity.so', 'lib/arm64-v8a/libFairGuard.so'):
    if n in replaced or n in extra: raise SystemExit('critical entry changed: ' + n)
c4 = zf.read('classes4.dex')
for t in (b'LmskzsInitProvider', b'LmskzsPayloadLoader', b'LmskzsHooks', b'lmskzs_app_name', b'GuardBoot', b'GuardEd25519'):
    if t not in c4: raise SystemExit('classes4 missing ' + t.decode())
for bad in (b'SignSpoof', b'StarryInitProvider', b'libstarry_magic', b'Yimo', b'Kyzt'):
    if bad in c4: raise SystemExit('classes4 contains forbidden ' + bad.decode())
c2 = zf.read('classes2.dex')
if b'dbcb6bbc8cfbef125cb598fb862e207a' not in c2: raise SystemExit('TapSignKit official cert MD5 backfill missing')
if zf.getinfo('assets/lvmeng/fg_orig.apk').compress_type != zipfile.ZIP_STORED: raise SystemExit('fg_orig.apk not STORED')
if esha(zf, 'assets/lvmeng/fg_orig.apk') != hashlib.sha256(open(sys.argv[1],'rb').read()).hexdigest(): raise SystemExit('fg_orig.apk != official base')
print('structure PASS: unchanged=%d replaced=%s added=%s' % (unchanged, sorted(replaced), sorted(added)))
PY
echo "[gate 8/9] 私有 hook 标识/导出 + 模板与其他游戏零改动"
"$NIXIANG_PYTHON" - "$HOOK" <<'PY'
import sys
b=open(sys.argv[1],'rb').read()
assert b'[LMSKZS]' in b and b'LmskzsHooks_nativeSync' in b and b'JNI_OnLoad' in b
for bad in (b'[KYZT]', b'[Yimo]', b'[HZSJ]', b'[Dwdlm]'):
    assert bad not in b, bad
print('hook identity PASS: [LMSKZS] + LmskzsHooks_nativeSync + JNI_OnLoad')
PY
git -C "$NIXIANG" diff --exit-code HEAD -- mod-menu/app mod-menu/menu-model mod-menu/menu-ui mod-menu/tools mod-menu/bootstrap-shared mod-menu/README.md mod-menu/MENU_DEFENSE_PLAN.md mod-menu/guard
echo "  template diff PASS (mod-menu 公共模板零改动)"
echo "[gate 9/9] Guard v2 随机参数结构校验（state.json）"
"$NIXIANG_PYTHON" - "$LMSKZS/build/guard/state.json" <<'PY'
import json,sys,re
s=json.load(open(sys.argv[1],encoding='utf-8'))
lo=s.get('layer_order')
assert isinstance(lo,list) and len(lo)==12 and sorted(lo)==list(range(12)), lo
assert re.match(r'^gcb_\d+_[0-9a-f]{8}$', s['core_build_id']), s['core_build_id']
assert re.match(r'^wm_\d+_[0-9a-f]{6}$', s['watermark']), s['watermark']
assert isinstance(s['params_variant'], int) and len(s['seed'])==64
print('guard v2 state PASS: core=%s variant=%d layer_order=%s' % (s['core_build_id'], s['params_variant'], lo))
PY
echo "[gate] ALL PASS"
