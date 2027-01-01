#!/usr/bin/env bash
# 霓虹深渊2（定制）nhsy2-dz 星光版装机：nhsy2dz_meta.sh 同步 official_apk.json 并从私有 nhsy2dz_meta.json 读 serial（锁定雷电-2 emulator-5558）与正式包路径。
# 只操作雷电-2（额外核对 boot_id），不碰雷电-1（emulator-5556）与手机；安装回执写 13_scratch/nhsy2dz，不覆盖正式版 .install_ok。
# 用户已明确授权：在雷电-2 卸载官方包并安装 nhsy2-dz 星光版（功能由人工 L3 测试，清单放行由用户在服务端操作）。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
NHSY2DZ="$NIXIANG/mod-menu/mod-menu-games/nhsy2-dz"
source "$NHSY2DZ/scripts/nhsy2dz_meta.sh"
nhsy2dz_sync_version_meta "$NIXIANG/04_scripts/霓虹深渊2/official_apk.json"
PKG="$NHSY2DZ_PKG"
APK="$NHSY2DZ_RELEASE_APK"
EXPECT_SERIAL="$NHSY2DZ_SERIAL"
EXPECT_BOOT_ID="ccfd1a72-2236-4bb4-ba4a-8b29b3e2bc30"
STATE_DIR="$NIXIANG/13_scratch/nhsy2dz"
SERIAL_FILE="$STATE_DIR/.device_serial_dz"
INSTALL_OK="$STATE_DIR/.install_ok_dz"
mkdir -p "$STATE_DIR"
printf '%s\n' "$EXPECT_SERIAL" > "$SERIAL_FILE"
md5f() { md5sum "$1" | awk '{print $1}'; }
[ "$EXPECT_SERIAL" = "emulator-5558" ] || { echo "ERROR: 定制版只允许装雷电-2 emulator-5558，当前 serial=${EXPECT_SERIAL}" >&2; exit 1; }
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
rm -f "$INSTALL_OK"
APK_MD5="$(md5f "$APK")"
APK_SIZE="$(wc -c < "$APK" | tr -d ' ')"
echo "[install] apk md5=$APK_MD5 size=$APK_SIZE serial=$EXPECT_SERIAL"
[ "$(adb -s "$EXPECT_SERIAL" get-state 2>/dev/null | tr -d '\r')" = "device" ] || { echo "ERROR: target device offline" >&2; exit 1; }
BOOT_ID="$(adb -s "$EXPECT_SERIAL" shell cat /proc/sys/kernel/random/boot_id 2>/dev/null | tr -d '\r\n')"
[ "$BOOT_ID" = "$EXPECT_BOOT_ID" ] || { echo "ERROR: boot_id=${BOOT_ID} 不是已核验的雷电-2（期望 ${EXPECT_BOOT_ID}），拒绝操作" >&2; exit 1; }
adb -s "$EXPECT_SERIAL" shell am force-stop "$PKG" || true
APK_PUSH="$(cygpath -m "$APK")"
if ! adb -s "$EXPECT_SERIAL" install -r -d --user 0 "$APK_PUSH"; then
  if [ "${NHSY2DZ_ALLOW_UNINSTALL:-0}" != "1" ]; then
    echo "ERROR: 覆盖安装失败（签名冲突）；未设 NHSY2DZ_ALLOW_UNINSTALL=1，拒绝卸载" >&2
    exit 1
  fi
  echo "[install] 按本轮用户授权：在雷电-2 卸载官方包并安装 nhsy2-dz 星光版（外置数据走 .nxreserve 保护）"
  EXT_DIR="/sdcard/Android/data/${PKG}"
  RSV_DIR="/sdcard/Android/data/${PKG}.nxreserve"
  HAS_ROOT=0
  if adb -s "$EXPECT_SERIAL" shell "su -c id" 2>/dev/null | grep -q "uid=0"; then HAS_ROOT=1; fi
  RESERVE_DONE=0
  if [ "$HAS_ROOT" = "1" ]; then
    EXT_LIST="$({ adb -s "$EXPECT_SERIAL" shell "su -c 'ls -A ${EXT_DIR}'" 2>/dev/null || true; } | tr -d '\r')"
    RSV_LIST="$({ adb -s "$EXPECT_SERIAL" shell "su -c 'ls -A ${RSV_DIR}'" 2>/dev/null || true; } | tr -d '\r')"
    if [ -n "${RSV_LIST}" ]; then
      echo "ERROR: 外置备胎 ${RSV_DIR} 已存在且非空，停止卸载防覆盖" >&2
      exit 1
    fi
    if [ -n "${EXT_LIST}" ]; then
      adb -s "$EXPECT_SERIAL" shell "su -c 'mv ${EXT_DIR} ${RSV_DIR}'"
      RSV_AFTER="$({ adb -s "$EXPECT_SERIAL" shell "su -c 'ls -A ${RSV_DIR}'" 2>/dev/null || true; } | tr -d '\r')"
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
    adb -s "$EXPECT_SERIAL" shell "su -c 'rmdir ${EXT_DIR}'" >/dev/null 2>&1 || true
    EXT_NOW="$({ adb -s "$EXPECT_SERIAL" shell "su -c 'ls -A ${EXT_DIR}'" 2>/dev/null || true; } | tr -d '\r')"
    if [ -n "${EXT_NOW}" ]; then
      echo "WARN: ${EXT_DIR} 非空，跳过备胎自动归位，请手动核对 ${RSV_DIR}" >&2
      return 0
    fi
    adb -s "$EXPECT_SERIAL" shell "su -c 'mv ${RSV_DIR} ${EXT_DIR}'" || true
    NEW_UID="$({ adb -s "$EXPECT_SERIAL" shell "su -c 'stat -c %u /data/data/${PKG}'" 2>/dev/null || true; } | tr -d '\r\n')"
    if [ -n "${NEW_UID}" ]; then
      adb -s "$EXPECT_SERIAL" shell "su -c 'chown -R ${NEW_UID}:${NEW_UID} ${EXT_DIR}'" || true
      adb -s "$EXPECT_SERIAL" shell "su -c 'restorecon -R ${EXT_DIR}'" >/dev/null 2>&1 || true
    fi
    echo "[install] 外置数据已归位 ${EXT_DIR}（属主 uid=${NEW_UID}）"
  }
  if ! adb -s "$EXPECT_SERIAL" uninstall "$PKG"; then
    echo "ERROR: 卸载官方包失败，中止安装" >&2
    exit 1
  fi
  if ! adb -s "$EXPECT_SERIAL" install --user 0 "$APK_PUSH"; then
    echo "ERROR: 星光版安装失败（外置备胎仍在 ${RSV_DIR}，未删除）" >&2
    exit 1
  fi
  restore_reserve
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$EXPECT_SERIAL" "$PKG" "$APK" --su
adb -s "$EXPECT_SERIAL" shell dumpsys package "$PKG" | grep -E "versionCode=|versionName=" | head -3 || true
printf '%s %s\nserial=%s\npackage=%s\n' "$APK_MD5" "$(date '+%Y-%m-%d %H:%M:%S')" "$EXPECT_SERIAL" "$PKG" > "$INSTALL_OK"
echo "[install] done: $PKG on $EXPECT_SERIAL"
