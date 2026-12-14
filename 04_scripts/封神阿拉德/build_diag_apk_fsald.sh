#!/usr/bin/env bash
# 封神阿拉德 诊断包构建（L1 离线）：仅替换 Assembly-CSharp.dll 为探针 DLL，
# 不加入星光模块、不改 DEX/Manifest/ABI。输出到 08_output/封神阿拉德/。
# 用法: bash 04_scripts/封神阿拉德/build_diag_apk_fsald.sh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
source "$ROOT/04_scripts/_common/env.sh"
APK_IN="$ROOT/02_apks/封神阿拉德/封神阿拉德_1.0_device_original.apk"
PROBE="${FSALD_PROBE_DLL:-$ROOT/13_scratch/fsald_analysis/probe/Assembly-CSharp.probe.dll}"
EXPECT_APK_SHA="5ee8dba11f39e8ebeea773e012fa5f291290c1a88048fc6c4fb88871c9b811e1"
EXPECT_PROBE_SHA="${FSALD_PROBE_SHA:-d78cae94d2cdc5865e61d985f16dd5a12d8930fc38bbb873a0472e6c0c71f641}"
KS="$ROOT/01_tools/starry_release.jks"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
KS_PASS="${STARRY_KS_PASS:-starry2026}"
OUT_DIR="$ROOT/08_output/封神阿拉德"
OUT="${FSALD_BUILD_OUT:-$OUT_DIR/fsald_diag_20261213_fix2.apk}"
EXPECT_OUT_SHA="${FSALD_EXPECT_OUT_SHA:-}"
STAGE="$ROOT/13_scratch/fsald_live_diag/stage"
MAN="$ROOT/13_scratch/fsald_live_diag/diag_manifest.json"
mkdir -p "$OUT_DIR" "$STAGE"
if [ -n "$EXPECT_OUT_SHA" ] && [ -f "$OUT" ] && [ "$(sha256sum "$OUT" | awk '{print $1}')" = "$EXPECT_OUT_SHA" ]; then
  echo "[skip] 已存在预期包，不覆盖: $OUT"
  echo "SHA256=$EXPECT_OUT_SHA"
  exit 0
fi
rm -rf "$STAGE"; mkdir -p "$STAGE/assets/bin/Data/Managed"

[ -f "$APK_IN" ] || { echo "缺原包: $APK_IN" >&2; exit 1; }
[ -f "$PROBE" ] || { echo "缺探针 DLL: $PROBE" >&2; exit 1; }
[ "$(sha256sum "$APK_IN" | awk '{print $1}')" = "$EXPECT_APK_SHA" ] || { echo "原包 sha256 不符" >&2; exit 1; }
[ "$(sha256sum "$PROBE" | awk '{print $1}')" = "$EXPECT_PROBE_SHA" ] || { echo "探针 DLL sha256 不符" >&2; exit 1; }
[ -f "$KS" ] || { echo "缺 keystore: $KS" >&2; exit 1; }

python3 - "$APK_IN" "$OUT.tmp.apk" "$PROBE" <<'PYZIP'
import sys, zipfile
src, dst, probe = sys.argv[1:]
target = 'assets/bin/Data/Managed/Assembly-CSharp.dll'
probe_data = open(probe, 'rb').read()
zin = zipfile.ZipFile(src, 'r')
zout = zipfile.ZipFile(dst, 'w')
for info in zin.infolist():
    zi = zipfile.ZipInfo(info.filename, date_time=info.date_time)
    zi.compress_type = info.compress_type
    zi.external_attr = info.external_attr
    zi.internal_attr = info.internal_attr
    zi.create_system = info.create_system
    if info.filename == target:
        data = probe_data
    else:
        data = zin.read(info.filename)
    zout.writestr(zi, data)
zout.close(); zin.close()
print('rebuilt with probe dll')
PYZIP
"$NIXIANG_ZIPALIGN" -f -p 4 "$OUT.tmp.apk" "$OUT.tmp.aligned.apk"
"$NIXIANG_APKSIGNER" sign --ks "$KS" --ks-key-alias "$KS_ALIAS" --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" --out "$OUT" "$OUT.tmp.aligned.apk"
"$NIXIANG_APKSIGNER" verify "$OUT" >/dev/null

BADGING="$("$NIXIANG_BUILD_TOOLS/aapt2" dump badging "$OUT" 2>/dev/null | head -2)"
printf '%s\n' "$BADGING" | grep -q "package: name='com.achao.ald.dev'" || { echo "包名不符" >&2; exit 1; }
printf '%s\n' "$BADGING" | grep -q "versionCode='1'" || { echo "versionCode 不符" >&2; exit 1; }
printf '%s\n' "$BADGING" | grep -q "versionName='1.0'" || { echo "versionName 不符" >&2; exit 1; }
CERT="$("$NIXIANG_APKSIGNER" verify --print-certs "$OUT" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p')"
[ -n "$CERT" ] || { echo "取证书失败" >&2; exit 1; }

python3 - "$APK_IN" "$OUT" "$PROBE" "$MAN" "$CERT" <<'PY'
import hashlib, json, sys, zipfile, os
src, dst, probe, man, cert = sys.argv[1:]
def entries(path):
    z = zipfile.ZipFile(path); out = {}
    for i in z.infolist():
        out[i.filename] = {'crc': i.CRC, 'size': i.file_size}
    return out
a = entries(src); b = entries(dst)
changed = sorted(set(a) ^ set(b))
diff = [n for n in a if n in b and a[n]['crc'] != b[n]['crc']]
starry = [n for n in b if n.endswith(('/libstarry_magic.so','/libwbmod.so','/libwbtext.so'))]
target = 'assets/bin/Data/Managed/Assembly-CSharp.dll'
probe_crc = None
z = zipfile.ZipFile(dst); probe_crc = z.getinfo(target).CRC
data = {
 'input_apk': src, 'output_apk': dst,
 'input_sha256': hashlib.sha256(open(src,'rb').read()).hexdigest(),
 'output_sha256': hashlib.sha256(open(dst,'rb').read()).hexdigest(),
 'probe_dll_sha256': hashlib.sha256(open(probe,'rb').read()).hexdigest(),
 'entry_added_or_removed': changed,
 'entry_crc_changed': diff,
 'changed_entry': target,
 'changed_entry_crc': probe_crc,
 'starry_so': starry,
 'signer_sha256': cert,
 'entries_total': len(b),
}
json.dump(data, open(man,'w',encoding='utf-8'), ensure_ascii=False, indent=2)
print('entries', len(b), 'changed', diff, 'added', changed, 'starry', starry)
PY
echo "OUT=$OUT"
echo "SHA256=$(sha256sum "$OUT" | awk '{print $1}')"
echo "CERT=$CERT"
echo "MANIFEST=$MAN"
NEW_SHA="$(sha256sum "$OUT" | awk '{print $1}')"
if [ -n "$EXPECT_OUT_SHA" ] && [ "$NEW_SHA" != "$EXPECT_OUT_SHA" ]; then echo "输出 SHA 与预期不符: $NEW_SHA" >&2; exit 1; fi
echo "INPUT_PROBE_SHA=$EXPECT_PROBE_SHA"
CLEAN_OK=1
for i in 1 2 3; do
  rm -f "$OUT.tmp.apk" "$OUT.tmp.aligned.apk" 2>/dev/null && break
  CLEAN_OK=0; sleep 1
done
if [ "$CLEAN_OK" = 0 ] && { [ -e "$OUT.tmp.apk" ] || [ -e "$OUT.tmp.aligned.apk" ]; }; then
  echo "[WARN] 临时文件清理失败（占用），打包与签名已完成且 SHA 校验通过: $OUT.tmp.apk $OUT.tmp.aligned.apk"
else
  echo "[ok] 临时文件已清理"
fi
