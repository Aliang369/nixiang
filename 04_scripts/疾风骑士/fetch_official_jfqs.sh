#!/usr/bin/env bash
# 疾风骑士：只读提取雷电当前安装的 TapTap 官方原版到 02_apks/疾风骑士/。
# 不预设新版本身份；记录版本、路径、签名、哈希与原生库，拒绝已知改包残留。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG_ROOT/04_scripts/_common/env.sh"
PKG="com.emay.wxsy.topon"
GAME="疾风骑士"
SERIAL="${SERIAL:-emulator-5554}"
ADB_BIN="${ADB_BIN:-adb}"
META_FILE="$SCRIPT_DIR/official_apk.json"
[[ "$("$ADB_BIN" -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')" == "device" ]] || { echo "错误: 设备 $SERIAL 不在 device 状态" >&2; exit 1; }
DUMP="$("$ADB_BIN" -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r')" || { echo "错误: dumpsys 失败" >&2; exit 1; }
VERSION_NAME="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionName=//p' | head -1)"
VERSION_CODE="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionCode=//p' | head -1 | awk '{print $1}')"
INSTALLER="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*installerPackageName=//p' | head -1)"
PRIMARY_ABI="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*primaryCpuAbi=//p' | head -1)"
[[ -n "$VERSION_NAME" && "$VERSION_CODE" =~ ^[0-9]+$ ]] || { echo "错误: 版本身份无效" >&2; exit 1; }
PACKAGE_PATHS="$("$ADB_BIN" -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p')"
PATH_COUNT="$(printf '%s\n' "$PACKAGE_PATHS" | sed '/^$/d' | wc -l | tr -d ' ')"
[[ "$PATH_COUNT" -eq 1 ]] || { echo "错误: 检测到 $PATH_COUNT 个 APK 路径，拒绝只拉其一" >&2; printf '%s\n' "$PACKAGE_PATHS" >&2; exit 1; }
REMOTE_APK="$(printf '%s\n' "$PACKAGE_PATHS" | sed -n '1p')"
case "$REMOTE_APK" in /data/app/*) ;; *) echo "错误: 非预期安装路径: $REMOTE_APK" >&2; exit 1 ;; esac
OUT_DIR="$NIXIANG_ROOT/02_apks/$GAME"
OUT="$OUT_DIR/${GAME}_${VERSION_NAME}_official.apk"
mkdir -p "$OUT_DIR"
REMOTE_MD5="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'md5sum $REMOTE_APK'" 2>/dev/null | tr -d '\r\n' | awk '{print $1}')"
[ -n "$REMOTE_MD5" ] || { echo "错误: 无法读取设备 APK md5" >&2; exit 1; }
if [[ -e "$OUT" ]]; then
  LOCAL_MD5="$(md5sum "$OUT" | awk '{print $1}')"
  [[ "$LOCAL_MD5" == "$REMOTE_MD5" ]] || { echo "错误: 本地已有同名 APK 且与设备不一致，拒绝覆盖: $OUT" >&2; exit 1; }
  echo "[fetch] existing official matches device md5=$LOCAL_MD5; skip pull"
else
  TMP="$OUT.part"
  TMP_WIN="$(cygpath -m "$TMP")"
  trap 'rm -f "$TMP" 2>/dev/null || true' EXIT
  "$ADB_BIN" -s "$SERIAL" shell "su -c 'cp \"$REMOTE_APK\" /data/local/tmp/jfqs_official_base.apk && chmod 644 /data/local/tmp/jfqs_official_base.apk'"
  MSYS_NO_PATHCONV=1 "$ADB_BIN" -s "$SERIAL" pull /data/local/tmp/jfqs_official_base.apk "$TMP_WIN"
  unzip -tq "$TMP" >/dev/null || { echo "错误: 拉取的 APK 无法通过 zip 完整性检查" >&2; exit 1; }
  BAD_HITS="$(unzip -Z1 "$TMP" | grep -E '^lib/[^/]+/(libstarry_magic|libwbmod|libSDKloading|libtoolChecker|libstarryguard|libjfqs_hook)\.so$' || true)"
  [[ -z "$BAD_HITS" ]] || { echo "错误: 设备上装的是改包（命中 ${BAD_HITS}），不是官方原版；拒绝入库" >&2; exit 1; }
  mv "$TMP" "$OUT"
  trap - EXIT
fi
"$ADB_BIN" -s "$SERIAL" shell "su -c 'rm -f /data/local/tmp/jfqs_official_base.apk'" >/dev/null 2>&1 || true
SIGNER_DN=""; SIGNER_SHA256=""; SIGNER_SHA1=""
CERTS="$("$NIXIANG_APKSIGNER" verify --print-certs "$OUT" 2>/dev/null || true)"
SIGNER_DN="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate DN: //p' | head -1)"
SIGNER_SHA256="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p' | head -1)"
SIGNER_SHA1="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate SHA-1 digest: //p' | head -1)"
[[ -n "$SIGNER_SHA256" ]] || { echo "错误: 无法读取包签名" >&2; exit 1; }
printf '%s\n' "$SIGNER_DN" | grep -qi 'binge2' && { echo "错误: 签名为斌哥壳，不是官方原版" >&2; exit 1; }
printf '%s\n' "$SIGNER_DN" | grep -qi 'StarryMagic' && { echo "错误: 签名为星光改包，不是官方原版" >&2; exit 1; }
python3 - "$META_FILE" "$OUT" "$VERSION_NAME" "$VERSION_CODE" "$INSTALLER" "$PRIMARY_ABI" "$SERIAL" "$REMOTE_APK" "$SIGNER_DN" "$SIGNER_SHA256" "$SIGNER_SHA1" <<'PYMETA'
import hashlib, json, os, sys, zipfile
from pathlib import Path
(meta, apk, vn, vc, installer, abi, serial, remote, signer_dn, signer_sha256, signer_sha1) = sys.argv[1:]
p = Path(apk); h256 = hashlib.sha256(); hmd5 = hashlib.md5()
with p.open('rb') as f:
    while True:
        b = f.read(4*1024*1024)
        if not b: break
        h256.update(b); hmd5.update(b)
with zipfile.ZipFile(p) as z:
    names = z.namelist()
    dex = sorted(n for n in names if n.startswith('classes') and n.endswith('.dex'))
    libs = sorted(n for n in names if n.startswith('lib/') and n.endswith('.so'))
    bad = [n for n in names if n.rsplit('/',1)[-1] in ('libstarry_magic.so','libwbmod.so','libSDKloading.so','libtoolChecker.so','libstarryguard.so','libjfqs_hook.so')]
    abis = sorted(set(n.split('/')[1] for n in libs if len(n.split('/')) > 2))
data = {
  'package': 'com.emay.wxsy.topon', 'game': '疾风骑士', 'channel': 'taptap', 'kind': 'official_from_device',
  'apk_path': apk, 'apk_exists': p.is_file(), 'version_name': vn, 'version_code': int(vc) if vc.isdigit() else vc,
  'installer': installer, 'primary_cpu_abi': abi, 'serial': serial, 'remote_path': remote,
  'size': os.stat(p).st_size, 'sha256': h256.hexdigest(), 'md5': hmd5.hexdigest(),
  'signer_dn': signer_dn, 'signer_sha256': signer_sha256, 'signer_sha1': signer_sha1,
  'no_mod_shell': not bad, 'bad_hits': bad, 'so_count': len(libs), 'dex_count': len(dex), 'dex': dex, 'abis': abis,
  'libs': libs,
}
tmp = Path(str(meta) + '.tmp')
tmp.write_text(json.dumps(data, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
os.replace(tmp, meta)
print(f"size={data['size']}\nmd5={data['md5']}\nsha256={data['sha256']}")
print(f"no_mod_shell={data['no_mod_shell']} dex={len(dex)} so={len(libs)} abis={abis}")
PYMETA
cat <<EOF
package=$PKG
versionName=$VERSION_NAME
versionCode=$VERSION_CODE
installer=$INSTALLER
primaryCpuAbi=$PRIMARY_ABI
serial=$SERIAL
remote=$REMOTE_APK
output=$OUT
signerDN=$SIGNER_DN
signerSHA256=$SIGNER_SHA256
signerSHA1=$SIGNER_SHA1
meta=$META_FILE
EOF
echo "DONE: $OUT"
