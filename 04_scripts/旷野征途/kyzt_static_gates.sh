#!/usr/bin/env bash
# 旷野征途 kyzt：装机前/交付前机器门禁汇总（只校验，不改 APK）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
APK="$NIXIANG/08_output/旷野征途/旷野征途_5.6_xgyx-releaseSigned.apk"
BASE="$NIXIANG/02_apks/旷野征途/旷野征途_5.6_taptap_official.apk"
CPP="$NIXIANG/mod-menu/mod-menu-games/kyzt/native/KyztMod.cpp"
KYZT="$NIXIANG/mod-menu/mod-menu-games/kyzt"
for f in "$APK" "$BASE" "$CPP"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
echo "[gate 1/8] release 包（禁用串、debuggable、版本一致性）"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game 旷野征途 --expect-vn 5.6 --expect-vc 56 --require-aapt2
echo "[gate 2/8] 正式包源码清洁"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CPP"
echo "[gate 3/8] 共享旧框架隔离"
bash "$NIXIANG/04_scripts/_common/check_framework_isolation.sh"
echo "[gate 4/8] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" --game 旷野征途
echo "[gate 5/8] zipalign + apksigner"
"$NIXIANG_ZIPALIGN" -c -v 4 "$APK" >/dev/null
echo "  zipalign 4 PASS"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 24 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n "1,14p"
echo "[gate 6/8] Guard schema2 release verify"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$KYZT" --game-id kyzt --package com.xf.kyzt --release --apksigner "$NIXIANG_APKSIGNER"
echo "[gate 7/8] 结构断言：官方未改条目 + 3 个替换 + 4 个新增 + TapTap 静态补丁"
"$NIXIANG_PYTHON" - "$BASE" "$APK" <<'PY'
import sys, zipfile, hashlib
zb, zf = zipfile.ZipFile(sys.argv[1]), zipfile.ZipFile(sys.argv[2])
sig = lambda n: n.startswith('META-INF/')
replaced = {'AndroidManifest.xml', 'classes.dex', 'classes2.dex'}
added = {'classes3.dex', 'classes4.dex', 'lib/arm64-v8a/libstarryguard.so', 'assets/starry_guard_pin.json'}
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n in replaced: continue
    if n not in zf.namelist(): raise SystemExit('missing entry: ' + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit('changed: ' + n)
    unchanged += 1
extra = {n for n in set(zf.namelist()) - set(zb.namelist()) if not sig(n)}
if extra != added: raise SystemExit('unexpected added entries: %r' % sorted(extra))
for n in ('lib/arm64-v8a/libil2cpp.so', 'assets/bin/Data/Managed/Metadata/global-metadata.dat', 'resources.arsc', 'lib/arm64-v8a/libunity.so'):
    if n in replaced or n in extra: raise SystemExit('critical entry changed: ' + n)
c4 = zf.read('classes4.dex')
for t in (b'KyztInitProvider', b'KyztPayloadLoader', b'KyztHooks', b'kyzt_app_name', b'GuardBoot', b'GuardEd25519'):
    if t not in c4: raise SystemExit('classes4 missing ' + t.decode())
for bad in (b'SignSpoof', b'StarryInitProvider', b'libstarry_magic', b'Jfqs', b'Bwlb4'):
    if bad in c4: raise SystemExit('classes4 contains forbidden ' + bad.decode())
if b'KillerApplication193' not in zf.read('classes3.dex'): raise SystemExit('classes3 killer missing')
if b'360c78f563dd471fa6df02cc68045a31' not in zf.read('classes.dex'): raise SystemExit('TapSignKit official cert md5 missing')
if b'Lcom/xiefeng/game2d/PrivacyActivity;' not in zf.read('classes2.dex'): raise SystemExit('PrivacyActivity missing')
print('structure PASS: unchanged=%d replaced=%s added=%s' % (unchanged, sorted(replaced), sorted(added)))
PY
echo "[gate 8/8] 私有 hook 标识/导出 + 模板与其他游戏零改动"
"$NIXIANG_PYTHON" - "$KYZT/build/payload/libkyzt_hook.so" <<'PY'
import sys
b=open(sys.argv[1],'rb').read()
assert b'[KYZT]' in b and b'KyztHooks_nativeSync' in b and b'JNI_OnLoad' in b
for bad in (b'[Jfqs]', b'[Bwlb4]', b'[Mwdl]', b'[Sycs1]', b'[Lfdl]', b'[Gyzw]'):
    assert bad not in b, bad
print('hook identity PASS: [KYZT] + KyztHooks_nativeSync + JNI_OnLoad')
PY
git -C "$NIXIANG" diff --exit-code HEAD -- mod-menu/app mod-menu/menu-model mod-menu/menu-ui mod-menu/tools mod-menu/bootstrap-shared mod-menu/mod-menu-games/jfqs mod-menu/mod-menu-games/bwlb4 mod-menu/mod-menu-games/gyzw mod-menu/mod-menu-games/yh
echo "[gate] ALL PASS"
