#!/usr/bin/env bash
# 现代战舰 — 装机前门禁 + 卸载官方/覆盖同签名星光包安装（用户已授权不备份数据干净安装）
# 用法: bash install_xdzj.sh --confirm xdzj-install:0.112.0.120516670:com.Shooter.ModernWarships:emulator-5556
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PKG="com.Shooter.ModernWarships"
SERIAL="emulator-5556"
EXPECTED_TOKEN="xdzj-install:0.112.0.120516670:${PKG}:${SERIAL}"
CONFIRM="${XDZJ_INSTALL_CONFIRM:-}"
while [[ $# -gt 0 ]]; do
  case "$1" in
    --confirm) CONFIRM="${2:-}"; shift 2 ;;
    --confirm=*) CONFIRM="${1#*=}"; shift ;;
    *) echo "ERROR: unknown arg $1" >&2; exit 2 ;;
  esac
done
[[ "$CONFIRM" == "$EXPECTED_TOKEN" ]] || { echo "拒绝: 需 --confirm $EXPECTED_TOKEN" >&2; exit 3; }

PY="${NIXIANG_PYTHON:-python}"
OUT_DIR="$NIXIANG/08_output/现代战舰"
APK_ASCII="$NIXIANG/13_scratch/xdzj_stage/work/final.apk"
# 优先用 ASCII 暂存包；若不存在则从 08_output 唯一正式包复制到 ASCII 暂存路径
if [ ! -s "$APK_ASCII" ]; then
  SRC="$(ls -1 "$OUT_DIR"/*_xdzj-releaseSigned.apk | head -1)"
  mkdir -p "$NIXIANG/13_scratch/xdzj_stage/work"
  cp -f "$SRC" "$APK_ASCII"
fi
[ -s "$APK_ASCII" ] || { echo "ERROR: APK missing" >&2; exit 1; }
BASE="$NIXIANG/02_apks/Modern Warships(官方原版).apk"
SO_SHA="8e72bb4aecc55da98268629ba49ffc6e61ba1648883e25152fda1dbc2be702a1"
META_SHA="92aa96876e00d8c008235984b7d9109023499c399397036920f1806d7b4201ae"
APK_WIN="$(cygpath -m "$APK_ASCII")"
BASE_WIN="$(cygpath -m "$BASE")"

echo "[install] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" \
  --apk "$APK_WIN" --base-apk "$BASE_WIN" \
  --expect-so-sha256 "$SO_SHA" --expect-metadata-sha256 "$META_SHA" \
  --needle "com/starry/magic/xdzj/XdzjInitProvider" --needle "com/starry/magic/xdzj/XdzjPayloadLoader" --needle "KillerApplication193"

printf '%s\n' "$SERIAL" > "$SCRIPT_DIR/.device_serial"
bash "$NIXIANG/04_scripts/_common/install_starry_apk.sh" --apk "$APK_WIN" --pkg "$PKG" --serial "$SERIAL" --clean --no-reserve

DEV_MD5="$(MSYS_NO_PATHCONV=1 adb -s "$SERIAL" shell "su -c 'md5sum /data/app/*/$PKG-*/base.apk'" 2>/dev/null | tr -d '\r' | awk '{print $1}' | head -1)"
LOCAL_MD5="$(md5sum "$APK_WIN" | awk '{print $1}')"
if [ -z "$DEV_MD5" ]; then
  BP="$(MSYS_NO_PATHCONV=1 adb -s "$SERIAL" shell pm path "$PKG" | head -1 | tr -d '\r' | sed 's/package://')"
  DEV_MD5="$(MSYS_NO_PATHCONV=1 adb -s "$SERIAL" shell "su -c 'md5sum $BP'" | tr -d '\r' | awk '{print $1}')"
fi
[ "$LOCAL_MD5" = "$DEV_MD5" ] || { echo "ERROR: installed md5 mismatch local=$LOCAL_MD5 dev=$DEV_MD5" >&2; exit 1; }

{
  printf '%s %s\n' "$LOCAL_MD5" "xdzj-installed.apk"
  printf 'serial=%s\n' "$SERIAL"
  printf 'package=%s\n' "$PKG"
} > "$SCRIPT_DIR/.install_ok"

bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$APK_WIN" --su
echo "[install] OK md5=$LOCAL_MD5"
