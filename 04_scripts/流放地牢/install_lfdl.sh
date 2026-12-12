#!/usr/bin/env bash
# ================================================================
#  流放地牢 TapTap 版 · 只装机 / 非破坏性覆盖安装
#
#  本包走 Strap 资产载荷布局：
#    assets/starry/{starry.dex,libstarry_magic.so,libc++_shared.so}
#  因此通用 install_starry_apk.sh 的 lib/arm64-v8a 检查不适用。
#
#  用法：
#    bash 04_scripts/流放地牢/install_lfdl.sh \
#      --apk 08_output/流放地牢/<apk> [--serial emulator-5554] [--dry-run]
#      [--uninstall-no-backup]
#
#  默认只尝试覆盖安装，绝不自动卸载/清数据。
#  --uninstall-no-backup 仅在用户明确授权时使用：卸载会删除应用私有数据和外置资源。
# ================================================================
set -euo pipefail

NIXIANG="${NIXIANG:-$(cd "$(dirname "$0")/../.." && pwd)}"
APK=""
PKG="com.lfdl.tap"
SERIAL="${ANDROID_SERIAL:-}"
DRY=0
UNINSTALL_NO_BACKUP=0

usage() {
  sed -n '2,17p' "$0" | sed 's/^# \{0,1\}//' >&2
  exit 2
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --apk) APK="${2:-}"; shift 2 ;;
    --pkg) PKG="${2:-}"; shift 2 ;;
    --serial) SERIAL="${2:-}"; shift 2 ;;
    --dry-run) DRY=1; shift ;;
    --uninstall-no-backup) UNINSTALL_NO_BACKUP=1; shift ;;
    -h|--help) usage ;;
    *) echo "ERROR: 未知参数 $1" >&2; usage ;;
  esac
done

[[ -n "$APK" && -f "$APK" ]] || { echo "ERROR: APK 不存在: ${APK}" >&2; exit 1; }
[[ "$PKG" == "com.lfdl.tap" ]] || { echo "ERROR: 本脚本只接受 com.lfdl.tap" >&2; exit 2; }

SDK_ROOT="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}"
[[ -n "$SDK_ROOT" ]] || { echo "ERROR: 未设置 ANDROID_HOME/ANDROID_SDK_ROOT" >&2; exit 1; }
BUILD_TOOLS="$(find "$SDK_ROOT/build-tools" -mindepth 1 -maxdepth 1 -type d | sort -V | tail -1)"

find_tool() {
  local name="$1" candidate
  for candidate in "$BUILD_TOOLS/$name" "$BUILD_TOOLS/$name.exe" "$BUILD_TOOLS/$name.bat"; do
    [[ -f "$candidate" ]] && { printf '%s\n' "$candidate"; return 0; }
  done
  return 1
}
APKSIGNER="$(find_tool apksigner)" || { echo "ERROR: 缺 apksigner: $BUILD_TOOLS" >&2; exit 1; }

ADB=(adb)
[[ -n "$SERIAL" ]] && ADB=(adb -s "$SERIAL")
adbx() { "${ADB[@]+"${ADB[@]}"}" "$@"; }
adb_ready="$(adbx get-state 2>/dev/null || true)"
[[ "$adb_ready" == "device" ]] || { echo "ERROR: 设备不可达: ${SERIAL:-<默认>}" >&2; exit 1; }

echo "== 流放地牢装机前置校验 =="
echo "  APK    = $APK"
echo "  size   = $(stat -c %s "$APK") B"
echo "  md5    = $(md5sum "$APK" | awk '{print $1}')"
echo "  pkg    = $PKG"
echo "  serial = ${SERIAL:-<默认>} dry=$DRY"

"$APKSIGNER" verify --print-certs "$APK" >/dev/null
signer="$("$APKSIGNER" verify --print-certs "$APK" 2>/dev/null | grep 'Signer #1 certificate DN:' | head -1 || true)"
[[ "$signer" == *"CN=StarryMagic"* ]] || { echo "ERROR: 签名不是 CN=StarryMagic" >&2; exit 1; }
echo "  ✓ 签名 CN=StarryMagic"

TMP="$(mktemp -d "$NIXIANG/13_scratch/lfdl_install.XXXXXX")"
cleanup() {
  case "$TMP" in
    "$NIXIANG"/13_scratch/lfdl_install.*) rm -rf -- "$TMP" ;;
    *) echo "WARN: 拒绝清理非预期临时目录: $TMP" >&2 ;;
  esac
}
trap cleanup EXIT
unzip -p "$APK" assets/starry/libstarry_magic.so > "$TMP/so"
unzip -p "$APK" assets/starry/starry.dex > "$TMP/starry.dex"
[[ -s "$TMP/so" && -s "$TMP/starry.dex" ]] || { echo "ERROR: 缺 Strap 资产载荷" >&2; exit 1; }
grep -aFq -- '[Lfdl]' "$TMP/so" || { echo "ERROR: so 缺 [Lfdl] 标签" >&2; exit 1; }
grep -aFq -- 'lfdl' "$TMP/so" || { echo "ERROR: so 缺 lfdl game_id" >&2; exit 1; }
grep -aFq -- 'com/starry/magic/menu/MenuService' "$TMP/starry.dex" \
  || { echo "ERROR: 资产 menu dex 缺 MenuService" >&2; exit 1; }
echo "  ✓ 资产载荷标签 / game_id / MenuService 齐备"
echo "  so sha256 = $(sha256sum "$TMP/so" | awk '{print $1}')"
echo "  dex sha256 = $(sha256sum "$TMP/starry.dex" | awk '{print $1}')"

echo "== 装机前产物门禁 =="
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" \
  --apk "$APK" \
  --base-apk "$NIXIANG/02_apks/流放地牢/流放地牢_1.0_tap.apk" \
  --menu-dex "$APK" \
  --menu-dex-name 'assets/starry/starry.dex' \
  --needle 'Lcom/starry/boot/Strap;' \
  --needle 'adbc803ef6afd19016b8d0ca12c2b600'

if [[ "$DRY" == 1 ]]; then
  if [[ "$UNINSTALL_NO_BACKUP" == 1 ]]; then
    echo "[dry-run] 将执行：${ADB[*]} uninstall ${PKG}（不备份）"
  fi
  echo "[dry-run] 将执行：${ADB[*]} install -r -d $APK"
  echo "DONE: dry-run"
  exit 0
fi

adbx shell am force-stop "$PKG" >/dev/null 2>&1 || true
if [[ "$UNINSTALL_NO_BACKUP" == 1 ]]; then
  echo "== 卸载官方包（用户已授权：不备份任何数据）=="
  set +e
  uninstall_out="$(adbx uninstall "$PKG" 2>&1)"
  uninstall_rc=$?
  set -e
  printf '%s\n' "$uninstall_out"
  if [[ $uninstall_rc -ne 0 ]] && [[ "$uninstall_out" != *"Unknown package"* ]] && [[ "$uninstall_out" != *"not installed"* ]]; then
    echo "ERROR: 卸载失败，未继续安装" >&2
    exit 1
  fi
fi

set +e
install_out="$(adbx install -r -d "$APK" 2>&1)"
install_rc=$?
set -e
printf '%s\n' "$install_out" | tail -5

if [[ $install_rc -ne 0 ]]; then
  if printf '%s\n' "$install_out" | grep -Eq 'INSTALL_FAILED_UPDATE_INCOMPATIBLE|signatures do not match'; then
    echo "ERROR: 设备上仍是官方签名，覆盖安装被系统拒绝。" >&2
    echo "       本脚本未卸载、未清数据。继续前需用户确认数据保留方案。" >&2
    exit 1
  fi
  echo "ERROR: 安装失败（非签名冲突），未执行卸载：$install_out" >&2
  exit 1
fi

echo "DONE: installed $PKG"
