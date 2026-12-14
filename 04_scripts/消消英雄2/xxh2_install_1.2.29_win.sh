#!/usr/bin/env bash
# ============================================================================
# 消消英雄2 1.2.29 — 雷电装机（Windows / Git Bash）
#
# 官方包 CN=Ranhao Kang 与星光包 CN=StarryMagic 异签：
#   默认只尝试覆盖安装；失败即退出，不自动卸载、不清数据。
#   取得用户当轮明确同意后：
#     XXH2_ALLOW_UNINSTALL=1 bash 04_scripts/消消英雄2/xxh2_install_1.2.29_win.sh
#   （会先 pm uninstall --user 0，再安装星光包；本地游戏数据清空）
#
# 用法：
#   bash 04_scripts/消消英雄2/xxh2_install_1.2.29_win.sh
#   XXH2_APK=<变体包> bash 04_scripts/消消英雄2/xxh2_install_1.2.29_win.sh
# ============================================================================
set -euo pipefail
export MSYS_NO_PATHCONV=1

NIXIANG="${NIXIANG:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)}"
case "$NIXIANG" in
  [A-Za-z]:*) NIXIANG="$(cygpath -u "$NIXIANG")" ;;
esac
NIXIANG="$(cd "$NIXIANG" && pwd -P)"
GAME="消消英雄2"
VERSION="1.2.29"
PKG="com.blina.match2.tt"
SERIAL="${ANDROID_SERIAL:-emulator-5554}"
SIGNED="${XXH2_APK:-$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_starry-releaseSigned.apk}"
SIGNED_WIN="$(cygpath -m "$SIGNED")"
REMOTE="/data/local/tmp/xxh2_starry_${VERSION}.apk"

[[ -f "$SIGNED" ]] || { echo "ERROR: 缺正式包 $SIGNED" >&2; exit 1; }
adb -s "$SERIAL" get-state >/dev/null 2>&1 || { echo "ERROR: 设备 $SERIAL 不在线" >&2; exit 1; }

echo "--- 设备与现状 ---"
adb -s "$SERIAL" shell getprop ro.serialno
adb -s "$SERIAL" shell dumpsys package "$PKG" 2>/dev/null \
  | grep -E "versionName|versionCode|firstInstallTime|lastUpdateTime" | head -4 || echo "  (未安装 $PKG)"

echo "--- push + 覆盖安装（默认不卸载）---"
adb -s "$SERIAL" push "$SIGNED_WIN" "$REMOTE" >/dev/null
set +e
OUT_INSTALL="$(adb -s "$SERIAL" install --no-incremental -r -d --user 0 "$SIGNED_WIN" 2>&1)"
RC=$?
set -e
echo "$OUT_INSTALL"

if [[ $RC -ne 0 ]]; then
  if echo "$OUT_INSTALL" | grep -qE "INSTALL_FAILED_UPDATE_INCOMPATIBLE|signatures do not match|INSTALL_PARSE_FAILED_INCONSISTENT_CERTIFICATES"; then
    echo
    echo "!! 异签名冲突：官方包（CN=Ranhao Kang）无法被星光包（CN=StarryMagic）覆盖。"
    if [[ "${XXH2_ALLOW_UNINSTALL:-0}" != "1" ]]; then
      echo "!! 默认不卸载（红线：不自动清数据/不卸载）。取得用户明确同意后重跑："
      echo "!!   XXH2_ALLOW_UNINSTALL=1 bash 04_scripts/消消英雄2/xxh2_install_1.2.29_win.sh"
      adb -s "$SERIAL" shell rm -f "$REMOTE" 2>/dev/null || true
      exit 3
    fi
    echo "!! XXH2_ALLOW_UNINSTALL=1 → 卸载官方包后安装星光包（本地数据清空）"
    adb -s "$SERIAL" shell am force-stop "$PKG" 2>/dev/null || true
    adb -s "$SERIAL" shell "su -c 'pm uninstall --user 0 $PKG'" || true
    adb -s "$SERIAL" install --no-incremental -d --user 0 "$SIGNED_WIN"
  else
    echo "!! 安装失败（非异签原因），见上方原始错误" >&2
    adb -s "$SERIAL" shell rm -f "$REMOTE" 2>/dev/null || true
    exit 4
  fi
fi

adb -s "$SERIAL" shell rm -f "$REMOTE" 2>/dev/null || true

echo "--- 装机后核对 ---"
adb -s "$SERIAL" shell dumpsys package "$PKG" 2>/dev/null \
  | grep -E "versionName|versionCode" | head -2
bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$SIGNED" --su || true
bash "$NIXIANG/04_scripts/_common/post_install_precheck.sh" --game "$GAME" --serial "$SERIAL" 2>&1 | tail -30 || true

echo "--- 完成 ---"
echo "请用户手动打开游戏（零截图红线），随后只读 logcat 核验："
echo "  adb -s $SERIAL logcat -s StarryMagic:V Match2:V | grep -E 'Match2|StarryACG'"
