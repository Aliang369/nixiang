#!/usr/bin/env bash
# 疾风骑士 jfqs：装机前/交付前机器门禁汇总（只校验，不改 APK）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
APK="$NIXIANG/08_output/疾风骑士/疾风骑士_70.0.4_xgyx-releaseSigned.apk"
BASE="$NIXIANG/02_apks/疾风骑士/疾风骑士_70.0.4_official.apk"
CPP="$NIXIANG/mod-menu/mod-menu-games/jfqs/native/JfqsMod.cpp"
JFQS="$NIXIANG/mod-menu/mod-menu-games/jfqs"
for f in "$APK" "$BASE" "$CPP"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
echo "[gate 1/8] release 包（禁用串、debuggable、版本一致性）"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game 疾风骑士 --expect-vn 70.0.4 --expect-vc 118 --require-aapt2
echo "[gate 2/8] 正式包源码清洁"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CPP"
echo "[gate 3/8] 共享旧框架隔离"
bash "$NIXIANG/04_scripts/_common/check_framework_isolation.sh"
echo "[gate 4/8] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" --game 疾风骑士
echo "[gate 5/8] zipalign + apksigner"
"$NIXIANG_ZIPALIGN" -c -v 4 "$APK" >/dev/null
echo "  zipalign 4 PASS"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 21 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n "1,14p"
echo "[gate 6/8] Guard schema2 release verify"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$JFQS" --game-id jfqs --package com.emay.wxsy.topon --release --apksigner "$NIXIANG_APKSIGNER"
echo "[gate 7/8] 结构断言：官方未改条目 + 3 个替换 + 3 个新增 + TapTap 静态补丁"
"$NIXIANG_PYTHON" - "$BASE" "$APK" <<'PY'
import sys, zipfile, hashlib
zb, zf = zipfile.ZipFile(sys.argv[1]), zipfile.ZipFile(sys.argv[2])
sig = lambda n: n.startswith('META-INF/')
replaced = {'AndroidManifest.xml', 'classes13.dex', 'classes14.dex'}
added = {'classes15.dex', 'lib/arm64-v8a/libstarryguard.so', 'assets/starry_guard_pin.json'}
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n in replaced: continue
    if n not in zf.namelist(): raise SystemExit('missing entry: ' + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit('changed: ' + n)
    unchanged += 1
extra = {n for n in set(zf.namelist()) - set(zb.namelist()) if not sig(n)}
if extra != added: raise SystemExit('unexpected added entries: %r' % sorted(extra))
for n in ('lib/arm64-v8a/libil2cpp.so', 'assets/bin/Data/Managed/Metadata/global-metadata.dat', 'resources.arsc', 'classes.dex'):
    if n in replaced or n in extra: raise SystemExit('critical entry changed: ' + n)
c15 = zf.read('classes15.dex')
for t in (b'JfqsInitProvider', b'JfqsPayloadLoader', b'JfqsHooks', b'jfqs_app_name', b'GuardBoot', b'GuardEd25519'):
    if t not in c15: raise SystemExit('classes15 missing ' + t.decode())
for bad in (b'SignSpoof', b'StarryInitProvider', b'libstarry_magic', b'Bwlb4'):
    if bad in c15: raise SystemExit('classes15 contains forbidden ' + bad.decode())
c13, c14 = zf.read('classes13.dex'), zf.read('classes14.dex')
if b'e28a5f390ab1a7590a032f05b3fde72a' not in c13: raise SystemExit('TapSignKit official cert md5 missing')
if b'Lcom/taptap/sdk/login/impl/utils/ClientLoginUtils;' not in c14: raise SystemExit('TapTap login class missing')
print('structure PASS: unchanged=%d replaced=%s added=%s' % (unchanged, sorted(replaced), sorted(added)))
PY
echo "[gate 8/8] 私有 hook 标识/导出 + 模板与其他游戏零改动"
"$NIXIANG_PYTHON" - "$JFQS/build/payload/libjfqs_hook.so" <<'PY'
import sys
b=open(sys.argv[1],'rb').read()
assert b'[Jfqs]' in b and b'JfqsHooks_nativeSync' in b and b'JNI_OnLoad' in b
for bad in (b'[Bwlb4]', b'[Mwdl]', b'[Sycs1]', b'[Lfdl]', b'[Gyzw]'):
    assert bad not in b, bad
print('hook identity PASS: [Jfqs] + JfqsHooks_nativeSync + JNI_OnLoad')
PY
git -C "$NIXIANG" diff --exit-code HEAD -- mod-menu/app mod-menu/menu-model mod-menu/menu-ui mod-menu/tools mod-menu/bootstrap-shared mod-menu/mod-menu-games/bwlb4 mod-menu/mod-menu-games/mwdl mod-menu/mod-menu-games/lfdl mod-menu/mod-menu-games/sycs1
echo "[gate] ALL PASS"
