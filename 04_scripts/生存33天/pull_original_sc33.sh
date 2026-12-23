#!/usr/bin/env bash
# 生存33天：从已授权雷电实例只读拉取当前安装的 TapTap 原版到 02_apks。
set -euo pipefail
export MSYS_NO_PATHCONV=1

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
SERIAL="$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial")"
[ -n "$SERIAL" ] || { echo "ERROR: empty device serial" >&2; exit 1; }
PKG="com.lgcb.scsst.sc33ttaptapwz37zgx3.dayssurvive"
ADB_BIN="${ADB_BIN:-adb}"

PATHS="$("$ADB_BIN" -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p')"
COUNT="$(printf '%s\n' "$PATHS" | grep -c . || true)"
[ "$COUNT" = "1" ] || { echo "ERROR: expected one installed APK path, got $COUNT" >&2; exit 1; }
REMOTE="$PATHS"
DUMP="$("$ADB_BIN" -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r')"
INSTALLER="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*installerPackageName=//p' | head -1)"
[ "$INSTALLER" = "com.taptap" ] || { echo "ERROR: installer is '$INSTALLER', expected com.taptap" >&2; exit 1; }
VERSION="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionName=//p' | head -1)"
[ -n "$VERSION" ] || { echo "ERROR: cannot read versionName" >&2; exit 1; }
SAFE_VERSION="$(printf '%s' "$VERSION" | sed 's/[^0-9A-Za-z._-]/_/g')"

DEST_DIR="$NIXIANG/02_apks/生存33天"
DEST="$DEST_DIR/生存33天_${SAFE_VERSION}_taptap_official_20261223.apk"
TMP="$DEST.pull.tmp"
mkdir -p "$DEST_DIR"
rm -f "$TMP"

echo "[pull] serial=$SERIAL package=$PKG version=$VERSION"
echo "[pull] remote=$REMOTE"
TMP_ARG="$(cygpath -m "$TMP")"
bash "$NIXIANG/04_scripts/_common/dev_pull_root.sh" "$REMOTE" "$TMP_ARG" --serial "$SERIAL"
DEV_SIZE="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'stat -c %s $REMOTE'" | tr -d '\r\n')"
DEV_MD5="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'md5sum $REMOTE'" | tr -d '\r\n' | awk '{print $1}')"
LOCAL_SIZE="$(wc -c < "$TMP" | tr -d ' ')"
LOCAL_MD5="$(md5sum "$TMP" | awk '{print $1}')"
[ "$LOCAL_SIZE" = "$DEV_SIZE" ] || { echo "ERROR: size mismatch local=$LOCAL_SIZE device=$DEV_SIZE" >&2; exit 1; }
[ "$LOCAL_MD5" = "$DEV_MD5" ] || { echo "ERROR: md5 mismatch local=$LOCAL_MD5 device=$DEV_MD5" >&2; exit 1; }
mv -f "$TMP" "$DEST"
REL="02_apks/生存33天/$(basename "$DEST")"
printf '%s\n' "$REL" > "$SCRIPT_DIR/.base_apk_path"
SHA256="$(sha256sum "$DEST" | awk '{print $1}')"
echo "[pull] local=$REL"
echo "[pull] size=$LOCAL_SIZE md5=$LOCAL_MD5 sha256=$SHA256"
