#!/usr/bin/env bash
# ================================================================
#  流放地牢 1.0 (com.lfdl.tap) · 星光直装包构建（可复现）
#
#  组成：
#   1) classes2.dex：TapTap 四处改点（patch_tap_login.py）+ Strap 引导 + AppActivity.onCreate 调用
#   2) assets/starry/{starry.dex,libstarry_magic.so,libc++_shared.so}
#   3) Manifest：+MenuService +3 条权限（binary patch，不动 Application/工厂）
#   4) apksigner（StarryMagic）
#
#  用法： bash 04_scripts/流放地牢/build_lfdl.sh [--work DIR] [--out APK]
#        [--base APK] [--so SO] [--menu APK] [--keystore JKS]
#        [--build-tools DIR] [--ndk-cxx SO]
#  前置： so 已构建，菜单 app-release.apk 存在
# ================================================================
set -euo pipefail
NIXIANG="${NIXIANG:-$(cd "$(dirname "$0")/../.." && pwd)}"
GAME="流放地牢"
BASE="${LFDL_BASE_APK:-$NIXIANG/02_apks/$GAME/流放地牢_1.0_tap.apk}"
SO="${LFDL_SO:-$NIXIANG/mod菜单/starry-mod-menu/libs_lfdl/arm64-v8a/libstarry_magic.so}"
MENU="${LFDL_MENU_APK:-$NIXIANG/mod菜单/starry-mod-menu/app/build/outputs/apk/release/app-release.apk}"
KS="${LFDL_KEYSTORE:-$NIXIANG/01_tools/starry_release.jks}"
OUT="$NIXIANG/08_output/$GAME/流放地牢_1.0_starry-releaseSigned.apk"
NDKCXX="${LFDL_NDK_CXX:-}"
BUILD_TOOLS="${ANDROID_BUILD_TOOLS:-}"
WORK="$NIXIANG/13_scratch/lfdl_build/stage"

while [[ $# -gt 0 ]]; do
  case "$1" in
    --work) WORK="$2"; shift 2 ;;
    --out) OUT="$2"; shift 2 ;;
    --base) BASE="$2"; shift 2 ;;
    --so) SO="$2"; shift 2 ;;
    --menu) MENU="$2"; shift 2 ;;
    --keystore) KS="$2"; shift 2 ;;
    --build-tools) BUILD_TOOLS="$2"; shift 2 ;;
    --ndk-cxx) NDKCXX="$2"; shift 2 ;;
    *) echo "unknown $1" >&2; exit 2 ;;
  esac
done

die() { echo "ERROR $*" >&2; exit 1; }

case "$WORK" in
  "$NIXIANG"/13_scratch/*) ;;
  *) die "work dir must stay under $NIXIANG/13_scratch: $WORK" ;;
esac
if LC_ALL=C grep -q '[^ -~]' <<< "$WORK"; then
  die "work dir must be ASCII-only: $WORK"
fi

if [[ -z "$BUILD_TOOLS" ]]; then
  SDK_ROOT="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}"
  [[ -n "$SDK_ROOT" ]] || die "set ANDROID_HOME/ANDROID_SDK_ROOT or --build-tools"
  BUILD_TOOLS="$(find "$SDK_ROOT/build-tools" -mindepth 1 -maxdepth 1 -type d | sort -V | tail -1)"
fi

find_bt_tool() {
  local name="$1" candidate
  for candidate in "$BUILD_TOOLS/$name" "$BUILD_TOOLS/$name.exe" "$BUILD_TOOLS/$name.bat"; do
    [[ -f "$candidate" ]] && { printf '%s\n' "$candidate"; return 0; }
  done
  return 1
}
APKSIGNER="$(find_bt_tool apksigner)" || die "apksigner missing under $BUILD_TOOLS"
ZIPALIGN="$(find_bt_tool zipalign)" || die "zipalign missing under $BUILD_TOOLS"

if [[ -z "$NDKCXX" ]]; then
  NDK_ROOT="${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:-${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}/ndk/27.0.12077973}}"
  NDK_HOST="${LFDL_NDK_HOST:-linux-x86_64}"
  case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) NDK_HOST="${LFDL_NDK_HOST:-windows-x86_64}" ;;
  esac
  NDKCXX="$NDK_ROOT/toolchains/llvm/prebuilt/$NDK_HOST/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"
fi

for f in "$BASE" "$SO" "$MENU" "$KS" "$NDKCXX"; do
  [[ -f "$f" ]] || die "missing $f"
done
if [[ -n "${JAVA_HOME:-}" ]]; then
  export PATH="$JAVA_HOME/bin:$PATH"
fi
SMALI="$NIXIANG/01_tools/smali"
PYTHON_BIN="$(command -v python3 || command -v python || true)"
[[ -n "$PYTHON_BIN" ]] || die "python3/python missing"

rm -rf -- "$WORK"
mkdir -p "$WORK/tree" "$WORK/add/assets/starry" "$(dirname "$OUT")"
echo "[1] 解 classes2.dex → smali"
unzip -o -q -p "$BASE" classes2.dex > "$WORK/classes2.dex"
bash "$SMALI/baksmali" d "$WORK/classes2.dex" -o "$WORK/tree" >/dev/null

echo "[2] TapTap 四处改点 + Strap 引导"
"$PYTHON_BIN" "$NIXIANG/04_scripts/$GAME/patch_tap_login.py" "$WORK/tree"
cp -r "$NIXIANG/04_scripts/$GAME/boot_smali/com" "$WORK/tree/"
"$PYTHON_BIN" "$NIXIANG/04_scripts/$GAME/patch_bootstrap.py" "$WORK/tree/com/cocos/game/AppActivity.smali"

echo "[3] 汇编 classes2.dex"
bash "$SMALI/smali" a -a 34 -o "$WORK/classes2.new.dex" "$WORK/tree" >/dev/null
ls -l "$WORK/classes2.new.dex"

echo "[4] Manifest binary patch"
unzip -o -q -p "$BASE" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
"$PYTHON_BIN" "$NIXIANG/04_scripts/$GAME/patch_lfdl_binary_manifest.py" "$WORK/AndroidManifest.xml" "$WORK/mf.patched" | tail -3

echo "[5] 载荷 assets/starry"
unzip -o -q -p "$MENU" classes.dex > "$WORK/add/assets/starry/starry.dex"
cp "$SO" "$WORK/add/assets/starry/libstarry_magic.so"
cp "$NDKCXX" "$WORK/add/assets/starry/libc++_shared.so"

echo "[6] 组装 APK"
cp "$BASE" "$WORK/p.apk"
cp "$WORK/classes2.new.dex" "$WORK/classes2.dex"
cd "$WORK"
zip -q -d p.apk classes2.dex AndroidManifest.xml >/dev/null
cp mf.patched AndroidManifest.xml
zip -X -0 -q p.apk classes2.dex AndroidManifest.xml
( cd "$WORK/add" && zip -X -0 -q "$WORK/p.apk" \
    assets/starry/starry.dex assets/starry/libstarry_magic.so assets/starry/libc++_shared.so )
"$ZIPALIGN" -P 16 -f 4 "$WORK/p.apk" "$WORK/p.aligned.apk"
"$ZIPALIGN" -c -P 16 4 "$WORK/p.aligned.apk"

echo "[7] 签名"
rm -f "$OUT" "$OUT.idsig"
"$APKSIGNER" sign --ks "$KS" --ks-key-alias starry \
  --ks-pass "pass:${STARRY_KS_PASS:-starry2026}" --key-pass "pass:${STARRY_KS_PASS:-starry2026}" \
  --out "$OUT" "$WORK/p.aligned.apk"
"$APKSIGNER" verify --print-certs "$OUT" | grep -E "Signer #1 certificate (DN|SHA-256)"
sha256sum "$OUT"
echo "[done] $OUT"
