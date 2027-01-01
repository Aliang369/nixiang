#!/usr/bin/env bash
# 霓虹深渊2 星光版装机：从 official_apk.json 读目标 serial（雷电-2 emulator-5558）。
# 用户已明确授权：卸载官方包后安装星光版（功能由人工 L3 测试）；异签名卸载前用 .nxreserve 保护外置数据。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
source "$NIXIANG/mod-menu/mod-menu-games/nhsy2/scripts/base_meta.sh"
PKG="com.veewo.neonabyss2"
SERIAL_FILE="$SCRIPT_DIR/.device_serial"
APK="$NHSY2_RELEASE_APK"
INSTALL_OK="$SCRIPT_DIR/.install_ok"
EXPECT_SERIAL="$("${NIXIANG_PYTHON:-python3}" -c 'import json,sys; print(json.load(open(sys.argv[1], encoding="utf-8"))["serial"])' "$NHSY2_META_FILE")"
md5f() { md5sum "$1" | awk '{print $1}'; }
[ -f "$SERIAL_FILE" ] || { echo "ERROR: missing ${SERIAL_FILE}" >&2; exit 1; }
SERIAL="$(tr -d '[:space:]' < "$SERIAL_FILE")"
[ -n "$SERIAL" ] && [ "$SERIAL" = "$EXPECT_SERIAL" ] || { echo "ERROR: unexpected serial ${SERIAL} (expect ${EXPECT_SERIAL})" >&2; exit 1; }
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
rm -f "$INSTALL_OK"
APK_MD5="$(md5f "$APK")"
APK_SIZE="$(wc -c < "$APK" | tr -d ' ')"
echo "[install] apk md5=$APK_MD5 size=$APK_SIZE serial=$SERIAL"
[ "$(adb -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')" = "device" ] || { echo "ERROR: target device offline" >&2; exit 1; }
adb -s "$SERIAL" shell am force-stop "$PKG" || true
APK_PUSH="$(cygpath -m "$APK")"
if ! adb -s "$SERIAL" install -r -d --user 0 "$APK_PUSH"; then
  if [ "${NHSY2_ALLOW_UNINSTALL:-0}" != "1" ]; then
    echo "ERROR: 覆盖安装失败（签名冲突）；未获卸载重装确认时拒绝卸载" >&2
    exit 1
  fi
  echo "[install] 按本轮用户授权：卸载本机官方包并安装星光版（外置数据走 .nxreserve 保护）"
  EXT_DIR="/sdcard/Android/data/${PKG}"
  RSV_DIR="/sdcard/Android/data/${PKG}.nxreserve"
  HAS_ROOT=0
  if adb -s "$SERIAL" shell "su -c id" 2>/dev/null | grep -q "uid=0"; then HAS_ROOT=1; fi
  RESERVE_DONE=0
  if [ "$HAS_ROOT" = "1" ]; then
    EXT_LIST="$({ adb -s "$SERIAL" shell "su -c 'ls -A ${EXT_DIR}'" 2>/dev/null || true; } | tr -d '\r')"
    RSV_LIST="$({ adb -s "$SERIAL" shell "su -c 'ls -A ${RSV_DIR}'" 2>/dev/null || true; } | tr -d '\r')"
    if [ -n "${RSV_LIST}" ]; then
      echo "ERROR: 外置备胎 ${RSV_DIR} 已存在且非空，停止卸载防覆盖" >&2
      exit 1
    fi
    if [ -n "${EXT_LIST}" ]; then
      adb -s "$SERIAL" shell "su -c 'mv ${EXT_DIR} ${RSV_DIR}'"
      RSV_AFTER="$({ adb -s "$SERIAL" shell "su -c 'ls -A ${RSV_DIR}'" 2>/dev/null || true; } | tr -d '\r')"
      if [ -z "${RSV_AFTER}" ]; then
        echo "ERROR: 外置备胎归位校验失败（备胎为空），中止卸载" >&2
        exit 1
      fi
      RESERVE_DONE=1
      echo "[install] 外置数据已落备胎 ${RSV_DIR}"
    fi
  fi
  restore_reserve() {
    [ "${RESERVE_DONE}" = "1" ] || return 0
    adb -s "$SERIAL" shell "su -c 'rmdir ${EXT_DIR}'" >/dev/null 2>&1 || true
    EXT_NOW="$({ adb -s "$SERIAL" shell "su -c 'ls -A ${EXT_DIR}'" 2>/dev/null || true; } | tr -d '\r')"
    if [ -n "${EXT_NOW}" ]; then
      echo "WARN: ${EXT_DIR} 非空，跳过备胎自动归位，请手动核对 ${RSV_DIR}" >&2
      return 0
    fi
    adb -s "$SERIAL" shell "su -c 'mv ${RSV_DIR} ${EXT_DIR}'" || true
    NEW_UID="$({ adb -s "$SERIAL" shell "su -c 'stat -c %u /data/data/${PKG}'" 2>/dev/null || true; } | tr -d '\r\n')"
    if [ -n "${NEW_UID}" ]; then
      adb -s "$SERIAL" shell "su -c 'chown -R ${NEW_UID}:${NEW_UID} ${EXT_DIR}'" || true
      adb -s "$SERIAL" shell "su -c 'restorecon -R ${EXT_DIR}'" >/dev/null 2>&1 || true
    fi
    echo "[install] 外置数据已归位 ${EXT_DIR}（属主 uid=${NEW_UID}）"
  }
  if ! adb -s "$SERIAL" uninstall "$PKG"; then
    echo "ERROR: 卸载官方包失败，中止安装" >&2
    exit 1
  fi
  if ! adb -s "$SERIAL" install --user 0 "$APK_PUSH"; then
    echo "ERROR: 星光版安装失败（外置备胎仍在 ${RSV_DIR}，未删除）" >&2
    exit 1
  fi
  restore_reserve
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
adb -s "$SERIAL" shell dumpsys package "$PKG" | grep -E "versionCode=|versionName=" | head -3 || true
printf '%s %s\nserial=%s\npackage=%s\n' "$APK_MD5" "$(date '+%Y-%m-%d %H:%M:%S')" "$SERIAL" "$PKG" > "$INSTALL_OK"
echo "[install] done: $PKG"
