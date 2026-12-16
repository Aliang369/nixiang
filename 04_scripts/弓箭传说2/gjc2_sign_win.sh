#!/usr/bin/env bash
# 蓝本：04_scripts/弓箭传说2/gjc2_sign.sh；本文件只做平台适配，校验判据只增不减。
# 输入：08_output/弓箭传说2/弓箭传说2_1.2.0_surgical-unsigned.apk
# 输出：08_output/弓箭传说2/弓箭传说2_1.2.0_surgical-releaseSigned.apk
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/gjc2_win_common.sh"

UNSIGNED="${GJC2_UNSIGNED:-$OUT_DIR/${GAME}_${VERSION}_surgical-unsigned.apk}"
SIGNED="$OUT_DIR/${GAME}_${VERSION}_surgical-releaseSigned.apk"
SO_BUILT="$OUT_LIBS/arm64-v8a/libstarry_magic.so"
SIGNER="$NIXIANG/01_tools/uber-apk-signer.jar"

ZIPALIGN_BIN="${ZIPALIGN_BIN:-$BUILD_TOOLS/zipalign.exe}"
[ -f "$ZIPALIGN_BIN" ] || ZIPALIGN_BIN="$BUILD_TOOLS/zipalign"
APKSIGNER_BIN="${APKSIGNER_BIN:-$BUILD_TOOLS/apksigner.bat}"
[ -f "$APKSIGNER_BIN" ] || APKSIGNER_BIN="$BUILD_TOOLS/apksigner"
PY="${NIXIANG_PYTHON:-$(command -v python3 || command -v python || true)}"

[ -f "$UNSIGNED" ] || { echo "ERROR: missing ${UNSIGNED}（先跑 surgical）" >&2; exit 1; }
[ -f "$KS" ] || { echo "ERROR: missing keystore $KS" >&2; exit 1; }
[ -f "$SO_BUILT" ] || { echo "ERROR: missing $SO_BUILT" >&2; exit 1; }
[ -f "$ZIPALIGN_BIN" ] || { echo "ERROR: missing zipalign $ZIPALIGN_BIN" >&2; exit 1; }
[ -f "$APKSIGNER_BIN" ] || { echo "ERROR: missing apksigner $APKSIGNER_BIN" >&2; exit 1; }
[ -n "$PY" ] || { echo "ERROR: no python" >&2; exit 1; }

WORK="$BUILD_ROOT/sign_work"
rm -rf "$WORK"; mkdir -p "$WORK"
ALIGNED="$WORK/aligned.apk"

echo "[sign] zipalign -f -p 4"
"$ZIPALIGN_BIN" -f -p 4 "$(winpath "$UNSIGNED")" "$(winpath "$ALIGNED")"

rm -f "$SIGNED"
SIGN_RC=0
"$APKSIGNER_BIN" sign \
  --ks "$(winpath "$KS")" --ks-key-alias "$KS_ALIAS" \
  --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" \
  --out "$(winpath "$SIGNED")" "$(winpath "$ALIGNED")" || SIGN_RC=$?
if [ "$SIGN_RC" -ne 0 ] || [ ! -f "$SIGNED" ]; then
  echo "[sign] apksigner 失败（rc=${SIGN_RC}），回落 uber-apk-signer"
  [ -f "$SIGNER" ] || { echo "ERROR: missing $SIGNER" >&2; exit 1; }
  "$JAVA_BIN" -jar "$(winpath "$SIGNER")" -a "$(winpath "$ALIGNED")" --out "$(winpath "$WORK/signed")" --allowResign \
    --ks "$(winpath "$KS")" --ksAlias "$KS_ALIAS" --ksPass "$KS_PASS" --ksKeyPass "$KS_PASS" >/dev/null
  CAND="$(ls -t "$WORK"/signed/*Signed*.apk 2>/dev/null | sed -n '1p' || true)"
  [ -n "$CAND" ] || { echo "ERROR: uber-apk-signer produced nothing" >&2; exit 1; }
  cp -f "$CAND" "$SIGNED"
fi
[ -f "$SIGNED" ] || { echo "ERROR: sign failed" >&2; exit 1; }
"$APKSIGNER_BIN" verify "$(winpath "$SIGNED")" >/dev/null || { echo "ERROR: apksigner verify failed" >&2; exit 1; }

"$PY" - "$(winpath "$BASE_APK")" "$(winpath "$SIGNED")" "$(winpath "$SO_BUILT")" <<'PY'
import hashlib, sys, zipfile
from pathlib import Path
base, signed, so_path = sys.argv[1:4]
so = Path(so_path).read_bytes()
changed = {'AndroidManifest.xml', 'classes3.dex'}
added = {'classes4.dex', 'classes5.dex', 'lib/arm64-v8a/libstarry_magic.so', 'lib/arm64-v8a/libc++_shared.so'}
with zipfile.ZipFile(base) as a, zipfile.ZipFile(signed) as b:
    an, bn = set(a.namelist()), set(b.namelist())
    nums = set()
    for n in bn:
        if n.startswith('classes') and n.endswith('.dex'):
            d = n[len('classes'):-len('.dex')]
            nums.add(int(d) if d else 1)
    top = max(nums) if nums else 0
    miss = [j for j in range(1, top + 1) if j not in nums]
    if miss: raise SystemExit('dex 编号缺口: %r' % miss)
    for n in an:
        if n in changed or n in added: continue
        if n.startswith('META-INF/') and (n == 'META-INF/MANIFEST.MF' or n.endswith(('.SF', '.RSA', '.DSA', '.EC'))):
            continue
        if n not in bn: raise SystemExit('signed lost entry: '+n)
        if hashlib.sha256(a.read(n)).digest() != hashlib.sha256(b.read(n)).digest():
            raise SystemExit('signed modified protected entry: '+n)
    extra = sorted(n for n in (bn - an - added)
                   if not (n.startswith('META-INF/') and
                           (n == 'META-INF/MANIFEST.MF' or n.endswith(('.SF', '.RSA', '.DSA', '.EC')))))
    if extra: raise SystemExit('signed unexpected added entries: %r' % extra)
    if hashlib.sha256(b.read('lib/arm64-v8a/libstarry_magic.so')).digest() != hashlib.sha256(so).digest():
        raise SystemExit('signed libstarry_magic.so != build output')
    c3 = b.read('classes3.dex')
    if b'b298339c438d6645a4b649b984360c26' not in c3:
        raise SystemExit('classes3.dex lost official MD5')
    c4 = b.read('classes4.dex')
    for s in [b'com/starry/magic/StarryInitProvider', b'com/starry/magic/menu/MenuService',
              b'com/starry/magic/sign/StarryAppComponentFactory']:
        if s not in c4: raise SystemExit('classes4.dex missing '+s.decode())
    c5 = b.read('classes5.dex')
    if b'bin/mt/signature/KillerApplication193' not in c5 or b'com.xq.archeroii.ua' not in c5:
        raise SystemExit('classes5.dex killer/pkg check failed')
    print('  signed entries check ok (dex=classes.dex..classes%d.dex)' % top)
PY

echo "[sign] done → $SIGNED"
echo "[sign] pkg    = $PKG"
echo "[sign] md5    = $(md5f "$SIGNED")"
echo "[sign] sha256 = $(sha256f "$SIGNED")"
echo "[sign] size   = $(filesize "$SIGNED") B"
