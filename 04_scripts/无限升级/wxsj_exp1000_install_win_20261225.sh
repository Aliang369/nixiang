#!/usr/bin/env bash
# 无限升级 13.101 / vc1650 星光版 经验倍率 1-1000：同签名覆盖安装（保留数据，不卸载）
# 入口： WXSJ_SERIAL=emulator-5556 bash 04_scripts/无限升级/wxsj_exp1000_install_win_20261225.sh
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
SERIAL="${WXSJ_SERIAL:-emulator-5556}"
PKG="com.xingzuodaoshi.infinityUpgrade"
APK="$NIXIANG/08_output/无限升级/无限升级_13.101_星光版_经验倍率1-1000.apk"
BASE="$NIXIANG/02_apks/无限升级_星光版_13.101.apk"

[[ -f "$APK" ]] || { echo "ERROR: missing APK $APK"; exit 1; }
adb -s "$SERIAL" get-state >/dev/null
echo "[1/5] 装机前门禁"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" | tail -8

echo "[2/5] 覆盖安装前现场（只读）"
adb -s "$SERIAL" shell "dumpsys package $PKG" 2>/dev/null | tr -d '\r' | grep -E 'versionCode=|versionName=|firstInstallTime=|lastUpdateTime=' | sed 's/^/  /' || true
echo "  pre-install exp_multi: $(adb -s "$SERIAL" shell "su -c 'grep ^exp_multi= /data/user/0/$PKG/files/starry_config.ini'" 2>/dev/null | tr -d '\r')"

echo "[3/5] 同签名覆盖安装（统一入口：adb 流式；pm install 在雷电报 restorecon 自动回退）"
bash "$NIXIANG/04_scripts/_common/install_starry_apk.sh" \
  --apk "$APK" --pkg "$PKG" --so-tag '[Wxsj]' --game-id wxsj --serial "$SERIAL" --no-seed

echo "[4/5] 装机完整性校验（设备 base.apk 与解出的 so 必须等于本地产物）"
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su

echo "[5/5] 安装后现场"
adb -s "$SERIAL" shell "dumpsys package $PKG" 2>/dev/null | tr -d '\r' | grep -E 'versionCode=|versionName=|firstInstallTime=|lastUpdateTime=' | sed 's/^/  /' || true
echo "  post-install exp_multi: $(adb -s "$SERIAL" shell "su -c 'grep ^exp_multi= /data/user/0/$PKG/files/starry_config.ini'" 2>/dev/null | tr -d '\r')"
echo "DONE $APK"
