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
#  前置： so 已构建（libs_lfdl/arm64-v8a），菜单 app-release.apk 存在
# ================================================================
set -euo pipefail
NIXIANG="${NIXIANG:-/Users/aliang/Documents/nixiang}"
GAME="流放地牢"
BASE="$NIXIANG/02_apks/$GAME/流放地牢_1.0_tap.apk"
SO="$NIXIANG/mod菜单/starry-mod-menu/libs_lfdl/arm64-v8a/libstarry_magic.so"
MENU="$NIXIANG/mod菜单/starry-mod-menu/app/build/outputs/apk/release/app-release.apk"
KS="$NIXIANG/01_tools/starry_release.jks"
OUT="$NIXIANG/08_output/$GAME/流放地牢_1.0_starry-releaseSigned.apk"
NDKCXX="${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/27.0.12077973}/toolchains/llvm/prebuilt/darwin-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"
WORK="${TMPDIR:-/tmp}/lfdl_build.$$"

while [[ $# -gt 0 ]]; do
  case "$1" in
    --work) WORK="$2"; shift 2 ;;
    --out) OUT="$2"; shift 2 ;;
    *) echo "unknown $1" >&2; exit 2 ;;
  esac
done

for f in "$BASE" "$SO" "$MENU" "$KS" "$NDKCXX"; do
  [[ -f "$f" ]] || { echo "ERROR missing $f" >&2; exit 1; }
done
export JAVA_HOME="${JAVA_HOME:-$HOME/Library/Java/JavaVirtualMachines/jdk-17.0.2.jdk/Contents/Home}"
export PATH="$JAVA_HOME/bin:$PATH"
BT="$HOME/Library/Android/sdk/build-tools/36.0.0"
SMALI="$NIXIANG/01_tools/smali"

rm -rf "$WORK"; mkdir -p "$WORK/tree" "$WORK/add/assets/starry" "$(dirname "$OUT")"
echo "[1] 解 classes2.dex → smali"
unzip -o -q -p "$BASE" classes2.dex > "$WORK/classes2.dex"
"$SMALI/baksmali" d "$WORK/classes2.dex" -o "$WORK/tree" >/dev/null

echo "[2] TapTap 四处改点 + Strap 引导"
python3 "$NIXIANG/04_scripts/$GAME/patch_tap_login.py" "$WORK/tree"
cp -r "$NIXIANG/04_scripts/$GAME/boot_smali/com" "$WORK/tree/"
python3 "$NIXIANG/04_scripts/$GAME/patch_bootstrap.py" "$WORK/tree/com/cocos/game/AppActivity.smali"

echo "[3] 汇编 classes2.dex"
"$SMALI/smali" a -a 34 -o "$WORK/classes2.new.dex" "$WORK/tree" >/dev/null
ls -l "$WORK/classes2.new.dex"

echo "[4] Manifest binary patch"
unzip -o -q -p "$BASE" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
python3 "$NIXIANG/04_scripts/$GAME/patch_lfdl_binary_manifest.py" "$WORK/AndroidManifest.xml" "$WORK/mf.patched" | tail -3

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

echo "[7] 签名"
rm -f "$OUT" "$OUT.idsig"
"$BT/apksigner" sign --ks "$KS" --ks-key-alias starry \
  --ks-pass "pass:${STARRY_KS_PASS:-starry2026}" --key-pass "pass:${STARRY_KS_PASS:-starry2026}" \
  --out "$OUT" "$WORK/p.apk"
"$BT/apksigner" verify --print-certs "$OUT" | grep -E "Signer #1 certificate (DN|SHA-256)" | head -2
echo "[done] $OUT"
