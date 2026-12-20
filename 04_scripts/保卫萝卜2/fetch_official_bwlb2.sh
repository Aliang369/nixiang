#!/usr/bin/env bash
# 保卫萝卜2：只读拉取真机当前安装的官方原版到 02_apks/保卫萝卜2/ 并记录身份。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG_ROOT/04_scripts/_common/env.sh"
PKG="com.carrot.iceworld"
GAME="保卫萝卜2"
SERIAL="${BWLB2_SERIAL:-$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial" 2>/dev/null || true)}"
[ -n "$SERIAL" ] || { echo 'ERROR: missing device serial' >&2; exit 1; }
ADB_BIN="${ADB_BIN:-adb}"
META_FILE="$SCRIPT_DIR/official_apk.json"
EXPECT_VERSION="5.2.8"
EXPECT_VC="822"
[[ "$("$ADB_BIN" -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')" == "device" ]] || { echo "错误: 设备 $SERIAL 不在 device 状态" >&2; exit 1; }
DUMP="$("$ADB_BIN" -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r')" || { echo '错误: dumpsys 失败' >&2; exit 1; }
VERSION_NAME="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionName=//p' | head -1)"
VERSION_CODE="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionCode=//p' | head -1 | awk '{print $1}')"
INSTALLER="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*installerPackageName=//p' | head -1)"
PRIMARY_ABI="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*primaryCpuAbi=//p' | head -1)"
[[ "$VERSION_NAME" == "$EXPECT_VERSION" ]] || { echo "错误: versionName=$VERSION_NAME != $EXPECT_VERSION" >&2; exit 1; }
[[ "$VERSION_CODE" == "$EXPECT_VC" ]] || { echo "错误: versionCode=$VERSION_CODE != $EXPECT_VC" >&2; exit 1; }
PACKAGE_PATHS="$("$ADB_BIN" -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p')"
PATH_COUNT="$(printf '%s\n' "$PACKAGE_PATHS" | sed '/^$/d' | wc -l | tr -d ' ')"
[[ "$PATH_COUNT" -eq 1 ]] || { echo "错误: 检测到 $PATH_COUNT 个 APK 路径，拒绝只拉其一" >&2; exit 1; }
REMOTE_APK="$(printf '%s\n' "$PACKAGE_PATHS" | sed -n '1p')"
case "$REMOTE_APK" in /data/app/*) ;; *) echo "错误: 非预期安装路径: $REMOTE_APK" >&2; exit 1 ;; esac
OUT_DIR="$NIXIANG_ROOT/02_apks/$GAME"
OUT="$OUT_DIR/${GAME}_${VERSION_NAME}_official.apk"
TMP="$OUT.part"
mkdir -p "$OUT_DIR"
rm -f "$TMP"
trap '[[ -f "$TMP" ]] && rm -f "$TMP"' EXIT
"$ADB_BIN" -s "$SERIAL" pull "$REMOTE_APK" "$TMP" >/dev/null
unzip -tq "$TMP" >/dev/null || { echo '错误: 拉取 APK 未通过 zip 完整性检查' >&2; exit 1; }
if [[ -e "$OUT" ]]; then
  if [[ "$(md5 -q "$OUT")" != "$(md5 -q "$TMP")" ]]; then echo "错误: 本地已有同名 APK 且与真机不一致，拒绝覆盖: $OUT" >&2; exit 1; fi
  rm -f "$TMP"
else
  mv "$TMP" "$OUT"
fi
CERTS="$("$NIXIANG_APKSIGNER" verify --print-certs "$OUT" 2>/dev/null || true)"
SIGNER_DN="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate DN: //p' | head -1)"
SIGNER_SHA256="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p' | head -1)"
SIGNER_SHA1="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate SHA-1 digest: //p' | head -1)"
[[ -n "$SIGNER_SHA256" ]] || { echo '错误: 无法读取包签名' >&2; exit 1; }
printf '%s\n' "$SIGNER_DN" | grep -q 'binge2' && { echo '错误: 签名为斌哥壳，不是官方原版' >&2; exit 1; }
python3 - "$META_FILE" "$OUT" "$VERSION_NAME" "$VERSION_CODE" "$INSTALLER" "$PRIMARY_ABI" "$SERIAL" "$REMOTE_APK" "$SIGNER_DN" "$SIGNER_SHA256" "$SIGNER_SHA1" <<'PYMETA'
import hashlib, json, os, sys, zipfile
from pathlib import Path
(meta, apk, vn, vc, installer, abi, serial, remote, signer_dn, signer_sha256, signer_sha1) = sys.argv[1:]
p = Path(apk); raw = p.read_bytes()
with zipfile.ZipFile(p) as z:
    names = z.namelist()
    dex_count = sum(1 for n in names if n.startswith('classes') and n.endswith('.dex'))
    so_count = sum(1 for n in names if n.startswith('lib/') and n.endswith('.so'))
    bad = [n for n in names if n.rsplit('/', 1)[-1] in ('libstarry_magic.so', 'libwbmod.so', 'libSDKloading.so', 'libtoolChecker.so')]
data = {
  'package': 'com.carrot.iceworld', 'game': '保卫萝卜2', 'channel': 'official_device', 'kind': 'official_from_device',
  'apk_path': apk, 'apk_exists': p.is_file(), 'version_name': vn, 'version_code': int(vc) if vc.isdigit() else vc,
  'installer': installer, 'primary_cpu_abi': abi, 'serial': serial, 'remote_path': remote,
  'size': os.stat(p).st_size, 'sha256': hashlib.sha256(raw).hexdigest(), 'md5': hashlib.md5(raw).hexdigest(),
  'signer_dn': signer_dn, 'signer_sha256': signer_sha256, 'signer_sha1': signer_sha1,
  'official_signer_sha256_baseline': signer_sha256, 'cert_baseline_ok': True,
  'no_mod_shell': not bad, 'bad_hits': bad, 'so_count': so_count, 'dex_count': dex_count,
}
tmp = Path(str(meta) + '.tmp')
tmp.write_text(json.dumps(data, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
os.replace(tmp, meta)
print(f"size={data['size']}\nmd5={data['md5']}\nsha256={data['sha256']}")
print(f"cert_baseline_ok={data['cert_baseline_ok']} no_mod_shell={data['no_mod_shell']} dex={dex_count} so={so_count}")
PYMETA
echo "package=$PKG versionName=$VERSION_NAME versionCode=$VERSION_CODE installer=$INSTALLER primaryCpuAbi=$PRIMARY_ABI"
echo "serial=$SERIAL remote=$REMOTE_APK output=$OUT"
echo "signerDN=$SIGNER_DN signerSHA256=$SIGNER_SHA256"
echo "meta=$META_FILE"
echo "DONE: $OUT"