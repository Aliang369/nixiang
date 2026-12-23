#!/usr/bin/env bash
# 阿瑞斯病毒：从雷电只读拉取当前已安装的斌哥改包，校验身份并登记元数据。
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG_ROOT/04_scripts/_common/env.sh"

GAME="阿瑞斯病毒"
PKG="com.zzonegame.aresvirus"
EXPECT_VERSION="2.0.0"
EXPECT_VC="50"
SERIAL="$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial")"
ADB_BIN="${ADB_BIN:-adb}"
PY_BIN="${NIXIANG_PYTHON:-python3}"
META_FILE="$SCRIPT_DIR/binge_apk.json"

[ -n "$SERIAL" ] || { echo "ERROR: empty device serial" >&2; exit 1; }
[ "$("$ADB_BIN" -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')" = "device" ] || { echo "ERROR: device not online" >&2; exit 1; }

DUMP="$("$ADB_BIN" -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r')"
VERSION_NAME="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionName=//p' | head -1)"
VERSION_CODE="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionCode=\([0-9][0-9]*\).*/\1/p' | head -1)"
INSTALLER="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*installerPackageName=//p' | head -1)"
PRIMARY_ABI="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*primaryCpuAbi=//p' | head -1)"
SPLITS="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*splits=//p' | head -1)"
[ "$VERSION_NAME" = "$EXPECT_VERSION" ] || { echo "ERROR: versionName=$VERSION_NAME expected=$EXPECT_VERSION" >&2; exit 1; }
[ "$VERSION_CODE" = "$EXPECT_VC" ] || { echo "ERROR: versionCode=$VERSION_CODE expected=$EXPECT_VC" >&2; exit 1; }
[ "$SPLITS" = "[base]" ] || { echo "ERROR: expected single base split, got $SPLITS" >&2; exit 1; }

PATHS="$("$ADB_BIN" -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p')"
COUNT="$(printf '%s\n' "$PATHS" | grep -c . || true)"
[ "$COUNT" = "1" ] || { echo "ERROR: expected one installed APK path, got $COUNT" >&2; exit 1; }
REMOTE="$PATHS"
case "$REMOTE" in /data/app/*) ;; *) echo "ERROR: unexpected install path $REMOTE" >&2; exit 1 ;; esac

OUT_DIR="$NIXIANG_ROOT/02_apks/$GAME"
OUT="$OUT_DIR/${GAME}_${VERSION_NAME}_斌哥改包.apk"
TMP="$OUT.pull.tmp"
mkdir -p "$OUT_DIR"
rm -f "$TMP"
trap 'if [ -f "$TMP" ]; then rm -f "$TMP"; fi' EXIT

bash "$NIXIANG_ROOT/04_scripts/_common/dev_pull_root.sh" "$REMOTE" "$TMP" --serial "$SERIAL"
DEV_SIZE="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'stat -c %s $REMOTE'" | tr -d '\r\n')"
DEV_MD5="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'md5sum $REMOTE'" | tr -d '\r\n' | awk '{print $1}')"
LOCAL_SIZE="$(wc -c < "$TMP" | tr -d ' ')"
LOCAL_MD5="$(md5sum "$TMP" | awk '{print $1}')"
[ "$LOCAL_SIZE" = "$DEV_SIZE" ] || { echo "ERROR: size mismatch local=$LOCAL_SIZE device=$DEV_SIZE" >&2; exit 1; }
[ "$LOCAL_MD5" = "$DEV_MD5" ] || { echo "ERROR: md5 mismatch local=$LOCAL_MD5 device=$DEV_MD5" >&2; exit 1; }
unzip -tq "$TMP" >/dev/null || { echo "ERROR: pulled APK failed zip integrity" >&2; exit 1; }

if [ -e "$OUT" ]; then
  OLD_MD5="$(md5sum "$OUT" | awk '{print $1}')"
  [ "$OLD_MD5" = "$LOCAL_MD5" ] || { echo "ERROR: existing local APK differs from device; refusing overwrite: $OUT" >&2; exit 1; }
  rm -f "$TMP"
  SOURCE_NOTE="device_verified_existing_identical"
else
  mv "$TMP" "$OUT"
  SOURCE_NOTE="pulled_from_device"
fi

CERTS="$("$NIXIANG_APKSIGNER" verify --print-certs "$OUT" 2>/dev/null || true)"
SIGNER_DN="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate DN: //p' | head -1)"
SIGNER_SHA256="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p' | head -1)"
SIGNER_SHA1="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate SHA-1 digest: //p' | head -1)"
printf '%s\n' "$SIGNER_DN" | grep -q 'binge2' || { echo "ERROR: signer DN does not contain binge2: $SIGNER_DN" >&2; exit 1; }

"$PY_BIN" - "$META_FILE" "$OUT" "$PKG" "$VERSION_NAME" "$VERSION_CODE" "$INSTALLER" "$PRIMARY_ABI" "$SERIAL" "$REMOTE" "$SIGNER_DN" "$SIGNER_SHA256" "$SIGNER_SHA1" "$SOURCE_NOTE" <<'PY'
import hashlib, json, os, sys, zipfile
meta, apk, pkg, vn, vc, installer, abi, serial, remote, dn, sha256_cert, sha1_cert, source_note = sys.argv[1:]
raw = open(apk, 'rb').read()
with zipfile.ZipFile(apk) as z:
    names = z.namelist()
dex = [n for n in names if n.startswith('classes') and n.endswith('.dex')]
so = [n for n in names if n.startswith('lib/') and n.endswith('.so')]
markers = [n for n in names if n.rsplit('/',1)[-1] in ('libwbmod.so','libSDKloading.so','libtoolChecker.so','libstarry_magic.so')]
data = {
  'game': '阿瑞斯病毒', 'kind': 'binge_mod_from_ldplayer', 'package': pkg,
  'version_name': vn, 'version_code': int(vc), 'installer': installer, 'primary_cpu_abi': abi,
  'serial': serial, 'remote_path': remote, 'apk_path': apk, 'source': source_note,
  'size': os.stat(apk).st_size, 'md5': hashlib.md5(raw).hexdigest(), 'sha256': hashlib.sha256(raw).hexdigest(),
  'signer_dn': dn, 'signer_sha256': sha256_cert, 'signer_sha1': sha1_cert,
  'dex_count': len(dex), 'dex': dex, 'so_count': len(so), 'so': so, 'shell_markers': markers,
}
open(meta, 'w', encoding='utf-8').write(json.dumps(data, ensure_ascii=False, indent=2) + '\n')
print('size=%d md5=%s sha256=%s dex=%d so=%d' % (data['size'], data['md5'], data['sha256'], len(dex), len(so)))
print('markers=' + ','.join(markers))
PY

echo "source=$SOURCE_NOTE"
echo "apk=$OUT"
echo "signerDN=$SIGNER_DN"
echo "signerSHA256=$SIGNER_SHA256"
echo "meta=$META_FILE"
