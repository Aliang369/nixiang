#!/usr/bin/env bash
# 无限升级 13.101 / vc1650 星光版（wxsj）经验倍率 1-1000
# 增量重打：以模拟器拉取的星光版 APK 为底包，只替换 lib/arm64-v8a/libstarry_magic.so，同 key 重签。
# 入口： bash 04_scripts/无限升级/wxsj_exp1000_pack_win_20261225.sh
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
BASE="$NIXIANG/02_apks/无限升级_星光版_13.101.apk"
SO="$NIXIANG/13_scratch/wxsj_exp1000/libs/arm64-v8a/libstarry_magic.so"
OUTDIR="$NIXIANG/08_output/无限升级"
OUT_APK="$OUTDIR/无限升级_13.101_星光版_经验倍率1-1000.apk"
WORK="$NIXIANG/13_scratch/wxsj_exp1000/pack"
BT="${WXSJ_BUILD_TOOLS:-C:/Users/Administrator/AppData/Local/Android/Sdk/build-tools/35.0.0}"
KS="$NIXIANG/01_tools/starry_release.jks"
KS_PASS="${STARRY_KS_PASS:-starry2026}"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
JAVA_HOME="${JAVA_HOME:-C:/Program Files/Microsoft/jdk-17.0.20.101-hotspot}"

[[ -f "$BASE" ]] || { echo "ERROR: missing base APK $BASE"; exit 1; }
[[ -f "$SO" ]] || { echo "ERROR: missing rebuilt so $SO"; exit 1; }
[[ -f "$BT/zipalign.exe" && -f "$BT/apksigner.bat" ]] || { echo "ERROR: build-tools missing at $BT"; exit 1; }
[[ -f "$KS" ]] || { echo "ERROR: missing signing key $KS"; exit 1; }
rm -rf "$WORK"
mkdir -p "$WORK" "$OUTDIR"

echo "[1/5] 增量重打（只换 so，其余条目透传）"
python "$NIXIANG/04_scripts/无限升级/pack_wxsj_vc1637_apk.py" --base "$BASE" --so "$SO" --out "$WORK/unsigned.apk"

echo "[2/5] zipalign + apksigner（同 Starry key）"
"$BT/zipalign.exe" -p -f 4 "$WORK/unsigned.apk" "$WORK/aligned.apk"
rm -f "$OUT_APK" "$OUT_APK.idsig"
JAVA_HOME="$JAVA_HOME" "$BT/apksigner.bat" sign \
  --ks "$KS" --ks-key-alias "$KS_ALIAS" \
  --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$OUT_APK" "$WORK/aligned.apk" >/dev/null
JAVA_HOME="$JAVA_HOME" "$BT/apksigner.bat" verify --verbose --print-certs "$OUT_APK" | head -20
"$BT/zipalign.exe" -c -v 4 "$OUT_APK" >/dev/null || { echo "ERROR: zipalign check failed"; exit 1; }

echo "[3/5] 产物逐条对账（底包 vs 成品）"
python - "$BASE" "$OUT_APK" "$SO" <<'PY'
import sys, zipfile, hashlib, os
base, out, so_path = sys.argv[1:4]
so = open(so_path, 'rb').read()
SO_ENTRY = 'lib/arm64-v8a/libstarry_magic.so'
def is_sig(n):
    u = n.upper()
    return n.startswith('META-INF/') and (u.endswith(('.SF', '.RSA', '.DSA', '.EC')) or u.endswith('MANIFEST.MF'))
with zipfile.ZipFile(base) as zb, zipfile.ZipFile(out) as zo:
    bo = [i for i in zb.infolist() if not is_sig(i.filename)]
    oo = [i for i in zo.infolist() if not is_sig(i.filename)]
    assert [i.filename for i in bo] == [i.filename for i in oo], 'entry list/order changed'
    changed = []
    for a, b in zip(bo, oo):
        da, db = zb.read(a), zo.read(b)
        if da != db:
            changed.append(a.filename)
    assert changed == [SO_ENTRY], 'unexpected changed entries: %r' % changed
    assert zo.read(SO_ENTRY) == so, 'packed so != built so'
    assert zb.testzip() is None and zo.testzip() is None
    print('  entries: base=%d out=%d (excl. META-INF signatures)' % (len(bo), len(oo)))
    print('  only changed entry:', changed[0])
    print('  preserved entries byte-identical: %d' % (len(bo) - 1))
    print('  packed so == built so: %s (%d B, md5 %s)' % (True, len(so), hashlib.md5(so).hexdigest()))
PY

echo "[4/5] 成品 so 字符串复核"
python - "$OUT_APK" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
so = z.read('lib/arm64-v8a/libstarry_magic.so')
assert 'Slider_经验倍率:1:1000\0'.encode('utf-8') in so
assert 'Slider_经验倍率:1:10\0'.encode('utf-8') not in so
assert b'[Wxsj]' in so and b'targetfuntional' in so
print('  APK 内 so 含 1:1000、不含旧 1:10，[Wxsj]/targetfuntional 在位')
PY

echo "[5/5] 指纹"
echo "  file: $OUT_APK"
echo "  size: $(wc -c < "$OUT_APK" | tr -d ' ')"
echo "  md5:  $(md5sum "$OUT_APK" | awk '{print $1}')"
echo "  sha256: $(sha256sum "$OUT_APK" | awk '{print $1}')"
echo "  so md5: $(md5sum "$SO" | awk '{print $1}')"
