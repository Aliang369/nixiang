#!/usr/bin/env bash
# 爆裂防线 1.03.02 新菜单星光版装机到雷电模拟器-1（emulator-5556）
# 授权：用户本轮明确允许「卸载官方包后安装星光版」，功能由人工测试。
# B3 / 干净安装纪律：不备份、不回填 /sdcard/Android/data/com.muyegame.blfx，不使用 pm uninstall -k。
set -euo pipefail
export MSYS_NO_PATHCONV=1
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="爆裂防线"
PKG="com.muyegame.blfx"
SERIAL_FILE="$SCRIPT_DIR/.device_serial"
APK="$NIXIANG/08_output/$GAME/${GAME}_1.03.02_blfx-releaseSigned.apk"
INSTALL_OK="$SCRIPT_DIR/.install_ok"
[ -f "$SERIAL_FILE" ] || { echo "ERROR: missing $SERIAL_FILE" >&2; exit 1; }
SERIAL="$(tr -d '[:space:]' < "$SERIAL_FILE")"
[ "$SERIAL" = "emulator-5556" ] || { echo "ERROR: serial 锁校验失败（$SERIAL != emulator-5556）" >&2; exit 1; }
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
export NIXIANG_LDPLAYER_CONSOLE="${NIXIANG_LDPLAYER_CONSOLE:-E:/leidian/LDPlayer14/ldconsole.exe}"
export NIXIANG_LDPLAYER_INDEX="${NIXIANG_LDPLAYER_INDEX:-1}"
"$NIXIANG_PYTHON" - "$SERIAL" "$NIXIANG_LDPLAYER_CONSOLE" "$NIXIANG_LDPLAYER_INDEX" <<'PY'
import sys
sys.path.insert(0, '04_scripts/_common')
from ldplayer_identity import observe
serial, console, idx = sys.argv[1], sys.argv[2], int(sys.argv[3])
r = observe(console, idx, serial=serial)
print('[install] identity confirmed serial=%s index=%d' % (r['facts']['serial'], r['scope']['index']))
PY
rm -f "$INSTALL_OK"
APK_MD5="$(md5sum "$APK" | awk '{print $1}')"
APK_PUSH="$(cygpath -m "$APK")"
echo "[install] apk md5=$APK_MD5 serial=$SERIAL"
adb -s "$SERIAL" get-state >/dev/null
adb -s "$SERIAL" shell am force-stop "$PKG" >/dev/null 2>&1 || true
if [ "${BLFX_FORCE_CLEAN:-0}" = "1" ]; then
  echo "[install] BLFX_FORCE_CLEAN=1：先普通卸载再全新安装（不备份外置数据）"
  adb -s "$SERIAL" uninstall "$PKG" || true
fi
if ! adb -s "$SERIAL" install -r -d --user 0 "$APK_PUSH"; then
  if [ "${BLFX_ALLOW_UNINSTALL:-0}" != "1" ]; then
    echo "ERROR: 覆盖安装失败（签名冲突）；未获 BLFX_ALLOW_UNINSTALL=1 时拒绝卸载" >&2
    exit 1
  fi
  echo "[install] 用户已确认卸载官方包：执行普通卸载（不带 -k，不备份/不恢复外置目录）"
  adb -s "$SERIAL" uninstall "$PKG"
  adb -s "$SERIAL" install --user 0 "$APK_PUSH"
fi
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK" --su
adb -s "$SERIAL" shell dumpsys package "$PKG" | grep -E "versionCode=|versionName=" | head -3 || true
printf '%s %s serial=%s\n' "$APK_MD5" "$(date '+%Y-%m-%d %H:%M:%S')" "$SERIAL" > "$INSTALL_OK"
echo "[install] done: $PKG on $SERIAL"
