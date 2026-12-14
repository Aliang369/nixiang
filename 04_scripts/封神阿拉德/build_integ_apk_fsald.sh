#!/usr/bin/env bash
# 封神阿拉德 集成诊断候选包（L1 离线）：v3 计数 + FsaldDiagConn 单次配置读取观测
# 加入私有 native 配置库 libstarry_magic.so 与 v7a libc++_shared.so；
# 新命名，绝不覆盖 fix1/fix2/原版。不安装。
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
source "$ROOT/04_scripts/_common/env.sh"
APK_IN="$ROOT/02_apks/封神阿拉德/封神阿拉德_1.0_device_original.apk"
PROBE="$ROOT/13_scratch/fsald_analysis/probe/Assembly-CSharp.integ.dll"
SO_CFG="$ROOT/13_scratch/fsald_framework/libs/armeabi-v7a/libstarry_magic.so"
NDK="${ANDROID_NDK_HOME:-$ROOT/01_tools/android-sdk/ndk/android-ndk-r27c}"
CXX_SH="$NDK/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/lib/arm-linux-androideabi/libc++_shared.so"
EXPECT_APK_SHA="5ee8dba11f39e8ebeea773e012fa5f291290c1a88048fc6c4fb88871c9b811e1"
EXPECT_PROBE_SHA="${FSALD_INTEG_SHA:-12a90c1791bc4021a4432592f6babd8fc6a1c7fe55b1485745a85037b8d11359}"
EXPECT_SO_SHA="4615b951ceb44a8734f1a71a95da5c35f49bc348bdd20e26cb071fdba70f7fba"
KS="$ROOT/01_tools/starry_release.jks"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
KS_PASS="${STARRY_KS_PASS:-starry2026}"
OUT_DIR="$ROOT/08_output/封神阿拉德"
OUT="$OUT_DIR/fsald_diag_20261214_integ.apk"
for f in "$APK_IN" "$PROBE" "$SO_CFG" "$CXX_SH" "$KS"; do [ -f "$f" ] || { echo "缺文件: $f" >&2; exit 1; }; done
[ "$(sha256sum "$APK_IN" | awk '{print $1}')" = "$EXPECT_APK_SHA" ] || { echo "原包 sha 不符" >&2; exit 1; }
[ "$(sha256sum "$PROBE" | awk '{print $1}')" = "$EXPECT_PROBE_SHA" ] || { echo "probe sha 不符: $(sha256sum "$PROBE"|awk '{print $1}')" >&2; exit 1; }
[ "$(sha256sum "$SO_CFG" | awk '{print $1}')" = "$EXPECT_SO_SHA" ] || { echo "native 配置库 sha 不符" >&2; exit 1; }
[ ! -f "$OUT" ] || { echo "输出已存在，拒绝覆盖: $OUT" >&2; exit 1; }

python3 - "$APK_IN" "$OUT.tmp.apk" "$PROBE" "$SO_CFG" "$CXX_SH" <<'PYZIP'
import sys, zipfile
src, dst, probe, so, cxx = sys.argv[1:]
target = 'assets/bin/Data/Managed/Assembly-CSharp.dll'
add = {'lib/armeabi-v7a/libstarry_magic.so': open(so,'rb').read(),
       'lib/armeabi-v7a/libc++_shared.so': open(cxx,'rb').read()}
zin = zipfile.ZipFile(src,'r'); zout = zipfile.ZipFile(dst,'w')
existing = set(zin.namelist())
for info in zin.infolist():
    zi = zipfile.ZipInfo(info.filename, date_time=info.date_time)
    zi.compress_type = info.compress_type; zi.external_attr = info.external_attr
    zi.internal_attr = info.internal_attr; zi.create_system = info.create_system
    data = open(probe,'rb').read() if info.filename == target else zin.read(info.filename)
    zout.writestr(zi, data)
for name, data in add.items():
    if name in existing: raise SystemExit('条目已存在: '+name)
    zi = zipfile.ZipInfo(name, date_time=(2026,12,14,0,0,0)); zi.compress_type = zipfile.ZIP_DEFLATED
    zi.external_attr = 0o644 << 16; zi.create_system = 3
    zout.writestr(zi, data)
zout.close(); zin.close()
print('rebuilt: probe + 2 libs')
PYZIP
"$NIXIANG_ZIPALIGN" -f -p 4 "$OUT.tmp.apk" "$OUT.tmp.aligned.apk"
"$NIXIANG_APKSIGNER" sign --ks "$KS" --ks-key-alias "$KS_ALIAS" --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" --out "$OUT" "$OUT.tmp.aligned.apk"
"$NIXIANG_APKSIGNER" verify "$OUT" >/dev/null
BADGING="$("$NIXIANG_BUILD_TOOLS/aapt2" dump badging "$OUT" 2>/dev/null | head -2)"
printf '%s
' "$BADGING" | grep -q "package: name='com.achao.ald.dev'" || { echo "包名不符" >&2; exit 1; }
printf '%s
' "$BADGING" | grep -q "versionCode='1'" || { echo "versionCode 不符" >&2; exit 1; }
printf '%s
' "$BADGING" | grep -q "versionName='1.0'" || { echo "versionName 不符" >&2; exit 1; }
printf '%s
' "$BADGING" | grep -q "native-code: 'armeabi-v7a'" || { echo "ABI 不符" >&2; exit 1; }
CERT="$("$NIXIANG_APKSIGNER" verify --print-certs "$OUT" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p')"
[ "$CERT" = "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" ] || { echo "证书不符: $CERT" >&2; exit 1; }

python3 - "$APK_IN" "$OUT" "$PROBE" "$CERT" <<'PY'
import hashlib, json, sys, zipfile
src, dst, probe, cert = sys.argv[1:]
def entries(p):
    z=zipfile.ZipFile(p); return {i.filename:{'crc':i.CRC,'size':i.file_size} for i in z.infolist()}
a=entries(src); b=entries(dst)
added=sorted(set(b)-set(a)); removed=sorted(set(a)-set(b))
crc=[n for n in a if n in b and a[n]['crc']!=b[n]['crc']]
allowed_add={'lib/armeabi-v7a/libstarry_magic.so','lib/armeabi-v7a/libc++_shared.so'}
expect_add=allowed_add|{'META-INF/NETEASE.RSA','META-INF/NETEASE.SF','META-INF/STARRY.RSA','META-INF/STARRY.SF'}
bad=[n for n in added if n not in expect_add] + [n for n in removed]
expect_crc={'assets/bin/Data/Managed/Assembly-CSharp.dll','META-INF/MANIFEST.MF'}
bad += [n for n in crc if n not in expect_crc]
print('added', added); print('removed', removed); print('crc_changed', crc)
if bad: print('BAD_ENTRIES', bad); sys.exit(1)
man={'input_apk':src,'output_apk':dst,
 'input_sha256':hashlib.sha256(open(src,'rb').read()).hexdigest(),
 'output_sha256':hashlib.sha256(open(dst,'rb').read()).hexdigest(),
 'probe_dll_sha256':hashlib.sha256(open(probe,'rb').read()).hexdigest(),
 'added':added,'removed':removed,'crc_changed':crc,
 'signer_sha256':cert,'entries_total':len(b),
 'dex_crc_unchanged': a.get('classes.dex',{}).get('crc')==b.get('classes.dex',{}).get('crc'),
 'manifest_crc_unchanged': a.get('AndroidManifest.xml',{}).get('crc')==b.get('AndroidManifest.xml',{}).get('crc')}
json.dump(man,open('13_scratch/fsald_live_diag/integ_manifest.json','w',encoding='utf-8'),ensure_ascii=False,indent=2)
print('dex_unchanged', man['dex_crc_unchanged'], 'manifest_unchanged', man['manifest_crc_unchanged'])
PY

echo "OUT=$OUT"
echo "SHA256=$(sha256sum "$OUT" | awk '{print $1}')"
echo "CERT=$CERT"
echo "-- native dep --"
"$NDK/toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-readelf.exe" -d "$SO_CFG" | grep NEEDED
"$NDK/toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-readelf.exe" -h "$SO_CFG" | grep -E 'Class:|Machine:'
rm -f "$OUT.tmp.apk" "$OUT.tmp.aligned.apk"
echo "[ok] 临时文件已清理"
