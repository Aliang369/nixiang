#!/usr/bin/env bash
# ================================================================
# 保卫萝卜2 5.2.8（斌哥改包）真机直装 — pipeline install 后端
#
# 用户 2026-12-20：「帮我把02文件内的保卫萝卜2安装到真机上面」
#   - 输入：02_apks/保卫萝卜2/保卫萝卜2_5.2.8_斌哥改包.apk（用户提供）
#   - 设备：f9a116a2（OPD2404 / Android 16 / arm64-v8a）
#   - 本轮只安装：不改包、不逆向、不做功能验收。
#   - 不卸载、不清数据：只尝试同签名覆盖安装；签名冲突则停并报告。
#   - 安装后闭环：verify_installed_apk.sh 比设备 base.apk md5 == 本地 APK；版本名核对。
#   - 启动观察另见 bwl2_launch_check.sh（单独 stage，不阻断安装结论）。
# ================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
GAME="保卫萝卜2"
PKG="com.carrot.iceworld"
ACTIVITY="com.carrot.iceworld.Agreement"
EXPECT_VN="5.2.8"
APK="$NIXIANG/02_apks/保卫萝卜2/保卫萝卜2_5.2.8_斌哥改包.apk"
EXPECT_MD5="f8e1c3141eda98f17d0dbc4ab9379411"
SERIAL_FILE="$SCRIPT_DIR/.device_serial"
INSTALL_OK="$SCRIPT_DIR/.install_ok"
SHOT_DIR="$NIXIANG/10_docs/保卫萝卜2/evidence_20261220"
SHOT="$SHOT_DIR/launch_screen.png"

[ -f "$SERIAL_FILE" ] || { echo "ERROR: missing ${SERIAL_FILE}（先跑 device_ready）" >&2; exit 1; }
SERIAL="$(tr -d '[:space:]' < "$SERIAL_FILE")"
[ -n "$SERIAL" ] || { echo "ERROR: empty serial" >&2; exit 1; }
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
APK_MD5="$(md5 -q "$APK")"
[ "$APK_MD5" = "$EXPECT_MD5" ] || { echo "ERROR: 本地 APK md5 变了: $APK_MD5" >&2; exit 1; }
adb -s "$SERIAL" get-state 2>/dev/null | tr -d '\r' | grep -qx device || { echo "ERROR: 设备 $SERIAL 不在线" >&2; exit 1; }
echo "[install] apk_md5=$APK_MD5 serial=$SERIAL"
rm -f "$INSTALL_OK"

# 1) 装机前产物门禁（查7 Manifest 形态 / 查12 TapTap 落地；其余查项不适用于用户提供的改包）
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK"

# 2) 只读现状：未装=全新安装；已装=只尝试同签名覆盖（不自动卸载）
BEFORE="$(adb -s "$SERIAL" shell pm path "$PKG" 2>/dev/null | tr -d '\r' | sed -n 's/^package://p' | head -1 || true)"
if [ -n "$BEFORE" ]; then
  echo "[install] 设备已装 $PKG: $BEFORE"
  adb -s "$SERIAL" shell dumpsys package "$PKG" 2>/dev/null | tr -d '\r' | grep -m1 'versionName=' || true
  echo "[install] 只尝试同签名覆盖安装（-r -d）；签名冲突则停，不自动卸载"
else
  echo "[install] 设备当前未装 $PKG → 全新安装"
fi

# 3) 装机策略闸门（pipeline.json install_policy=overlay_only）
bash "$NIXIANG/04_scripts/_common/install_guard.sh" "$GAME" --cmd "adb -s $SERIAL install -r -d --user 0 $APK"

# 4) 安装（失败不卸载重试）
if ! adb -s "$SERIAL" install -r -d --user 0 "$APK"; then
  echo "ERROR: adb install 失败（常见原因：签名冲突 INSTALL_FAILED_UPDATE_INCOMPATIBLE）" >&2
  echo "       本轮不自动卸载；卸载会清本地数据，须用户明确授权后才可做。" >&2
  exit 1
fi

# 5) 安装后闭环：设备 base.apk md5 == 本地 APK（KSU 真机用 --su 读 /data/app）
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su

# 6) 版本核对
VERSION_LINE="$(adb -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r' | grep -m1 'versionName=' || true)"
echo "[install] $VERSION_LINE"
printf '%s' "$VERSION_LINE" | grep -q "versionName=$EXPECT_VN" || { echo "ERROR: 设备 versionName 不是 $EXPECT_VN" >&2; exit 1; }

printf 'apk_md5=%s\nserial=%s\ninstalled_at=%s\n' "$APK_MD5" "$SERIAL" "$(date '+%Y-%m-%d %H:%M:%S')" > "$INSTALL_OK"
echo "[install] done: $PKG (安装成功 + base.apk md5 闭环通过)"
