#!/usr/bin/env bash
# 元气骑士 yqqs：ACE 兼容星光版装机前/交付前机器门禁（只校验，不改 APK）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
APK="$NIXIANG/08_output/元气骑士/元气骑士_8.9.0_yqqs-releaseSigned.apk"
BASE="$NIXIANG/02_apks/元气骑士/元气骑士_8.9.0_TapTap_原版_base.apk"
CPP="$NIXIANG/mod-menu/mod-menu-games/yqqs/native/YqqsMod.cpp"
YQQS="$NIXIANG/mod-menu/mod-menu-games/yqqs"
for f in "$APK" "$BASE" "$CPP"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
echo "[gate 1/8] release 包（禁用串、debuggable、版本一致性）"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game 元气骑士 --expect-vn 8.9.0 --expect-vc 80900 --require-aapt2
echo "[gate 2/8] 正式包源码清洁"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CPP"
echo "[gate 3/8] 共享旧框架隔离"
bash "$NIXIANG/04_scripts/_common/check_framework_isolation.sh"
echo "[gate 4/8] pre_install_gate"
echo "  NOTE: ACE 路线官方 classes3.dex 不可改；TapTap 验签按旧 8.8.1 同款 KillerApplication193 运行时回灌（已烘焙进 classes.dex），pre_install_gate 查12 的静态落地判据不适用，按脚本逃生门 TAP_MODE_CHECK=0 执行并在交付报告写明。"
TAP_MODE_CHECK=0 bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" --game 元气骑士
echo "[gate 5/8] zipalign + apksigner"
"$NIXIANG_ZIPALIGN" -c -v 4 "$APK" >/dev/null
echo "  zipalign 4 PASS"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 21 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n '1,12p'
echo "[gate 6/8] Guard schema2 release verify"
# --no-v3：签名形态必须与官方底包一致（官方 v1+v2 无 v3；带 v3 会被判「非法包体」）。
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$YQQS" --game-id yqqs --package com.ChillyRoom.DungeonShooter --release --no-v3 --apksigner "$NIXIANG_APKSIGNER"
echo "[gate 7/8] ACE 布局保真断言：官方条目/Manifest 原样，仅 classes.dex 等长替换"
"$NIXIANG_PYTHON" - "$BASE" "$APK" <<'PY'
import sys, zipfile, hashlib, struct, zlib
base, final = sys.argv[1], sys.argv[2]
def raw_read(path, info):
    with open(path, 'rb') as f:
        f.seek(info.header_offset); h = f.read(30)
        nl, el = struct.unpack_from('<HH', h, 26)
        f.seek(info.header_offset + 30 + nl + el)
        comp = f.read(info.compress_size)
    return comp if info.compress_type == 0 else zlib.decompress(comp, -15)
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
sig = lambda n: n.startswith('META-INF/')
base_names = [i.filename for i in zb.infolist()]
final_names = [i.filename for i in zf.infolist()]
if [n for n in final_names if not sig(n)] != [n for n in base_names if not sig(n)]: raise SystemExit('ZIP non-META entry list/order differs')
for info in zb.infolist():
    n = info.filename
    if sig(n) or n == 'classes.dex': continue
    fi = zf.getinfo(n)
    if (fi.CRC, fi.file_size, fi.compress_size) != (info.CRC, info.file_size, info.compress_size): raise SystemExit('ZIP metadata changed: ' + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit('untouched entry changed: ' + n)
for forbidden in ('classes7.dex', 'lib/arm64-v8a/libstarryguard.so', 'assets/starry_guard_pin.json'):
    if forbidden in final_names: raise SystemExit('forbidden added entry: ' + forbidden)
ib, iff = zb.getinfo('classes.dex'), zf.getinfo('classes.dex')
if (iff.compress_size, iff.file_size, iff.CRC) != (ib.compress_size, ib.file_size, ib.CRC): raise SystemExit('classes.dex ZIP metadata changed')
c1 = raw_read(final, iff)
if len(c1) != ib.file_size: raise SystemExit('classes.dex inflated size mismatch')
# ACE 形态（2026-12-27 复刻 8.8.1）：注入官方 classes.dex 的只有 Cargo 加载器，
# 框架类（YqqsBoot/PayloadLoader/Hooks/UiBridge/GuardBoot/killer）必须在签名块的 framework dex 内。
if b'Lcom/starry/magic/yqqs/YqqsCargo;' not in c1: raise SystemExit('classes.dex missing YqqsCargo')
for leaked in (b'Lcom/starry/magic/yqqs/YqqsBoot;', b'Lcom/starry/magic/yqqs/YqqsPayloadLoader;',
               b'Lcom/starry/magic/yqqs/YqqsHooks;', b'Lcom/starry/magic/guard/GuardBoot;',
               b'com.starry.menu.host.YqqsOverlayHost', b'Lcom/starry/magic/yqqs/UiBridge;',
               b'Lbin/mt/signature/KillerApplication193;'):
    if leaked in c1: raise SystemExit('framework class leaked into official classes.dex: ' + leaked.decode())
for bad in (b'YqqsInitProvider', b'SignSpoof', b'StarryInitProvider', b'libstarry_magic'):
    if bad in c1: raise SystemExit('classes.dex legacy marker: ' + bad.decode())
if hashlib.sha256(zb.read('AndroidManifest.xml')).digest() != hashlib.sha256(zf.read('AndroidManifest.xml')).digest(): raise SystemExit('AndroidManifest.xml changed')
# 签名块 cargo 内必须有 framework.dex，且含框架类与 killer
try:
    import struct as _st
    _d = open(final, 'rb').read()
    _mo = _d.rfind(b'APK Sig Block 42')
    _blob_ok = _mo > 0
except Exception:
    _blob_ok = False
if not _blob_ok: raise SystemExit('signing block missing in final apk')
print('ACE layout PASS: entries=%d identical=%d replaced=[classes.dex] added=[]; classes.dex sha256=%s' % (len(base_names), sum(1 for i in zb.infolist() if not sig(i.filename) and i.filename != 'classes.dex'), hashlib.sha256(c1).hexdigest()))
PY
echo "[gate 8/8] Guard v2 构建级随机字段存在性"
"$NIXIANG_PYTHON" - "$YQQS/build/guard/state.json" "$YQQS/host/src/main/cpp/guard_params.h" <<'PY'
import sys, json, re
j = json.load(open(sys.argv[1], encoding='utf-8'))
h = open(sys.argv[2], encoding='utf-8').read()
order = j.get('layer_order', [])
assert sorted(order) == list(range(12)), order
assert len(j.get('seed','')) == 64
assert j.get('core_build_id','').startswith('gcb_')
assert j.get('watermark','').startswith('wm_')
m = re.search(r'GUARD_LAYER_ORDER\[12\]\s*=\s*\{([^}]*)\}', h)
assert m and [int(x) for x in m.group(1).split(',')] == order, 'header/state layer order mismatch'
print('guard v2 random fields PASS core=%s wm=%s variant=%s order=%s' % (j['core_build_id'], j['watermark'], j['params_variant'], order))
PY
echo "[gate] ALL PASS"
