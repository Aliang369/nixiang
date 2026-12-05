#!/usr/bin/env bash
# 植物大战僵尸2 4.3.0 TapTap — 星光版外科组装
# 输入：官方 TapTap APK、已构建 libstarry_magic.so、当前菜单 classes10.dex
# 输出：08_output/植物大战僵尸2/植物大战僵尸2_4.3.0_starry-releaseSigned.apk
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
GAME="植物大战僵尸2"
BASE="$NIXIANG/02_apks/$GAME/植物大战僵尸2_4.3.0_taptap_official_from_device.apk"
SO="$NIXIANG/mod菜单/starry-mod-menu/libs_zwdzjs2/arm64-v8a/libstarry_magic.so"
MENU_DEX="$NIXIANG/mod菜单/starry-mod-menu/templates/zwdzjs2_menu_current/classes10.dex"
NDKCXX="${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/27.0.12077973}/toolchains/llvm/prebuilt/darwin-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"
KS="$NIXIANG/01_tools/starry_release.jks"
OUT="$NIXIANG/08_output/$GAME/植物大战僵尸2_4.3.0_starry-releaseSigned.apk"
WORK="$(mktemp -d "$NIXIANG/13_scratch/zwdzjs2_surgical.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

SMALI="$NIXIANG/01_tools/smali/smali"
BAKSMALI="$NIXIANG/01_tools/smali/baksmali"
BT="$HOME/Library/Android/sdk/build-tools/36.0.0"
AAPT2="$BT/aapt2"
ZIPALIGN="$BT/zipalign"
APKSIGNER="$BT/apksigner"
OFFICIAL_SHA="3a1c2a8429a574573d07eb568753285b3b0be89e339c8fbc41e0c6351bd77986"
LIB_SRC_SHA="a16dd0b856223b5760f0844231b89b9e9fa4289541daaeb2db9b9160fc542967"

sha256f() {
  if command -v shasum >/dev/null 2>&1; then shasum -a 256 "$1" | awk '{print $1}';
  else sha256sum "$1" | awk '{print $1}'; fi
}
md5f() {
  if command -v md5 >/dev/null 2>&1; then md5 -q "$1";
  else md5sum "$1" | awk '{print $1}'; fi
}

for f in "$BASE" "$SO" "$MENU_DEX" "$NDKCXX" "$KS" "$SMALI" "$BAKSMALI" "$ZIPALIGN" "$APKSIGNER"; do
  [[ -f "$f" || -x "$f" ]] || { echo "ERROR missing $f" >&2; exit 1; }
done
[[ "$(sha256f "$BASE")" == "$OFFICIAL_SHA" ]] \
  || { echo "ERROR official APK SHA mismatch" >&2; exit 1; }

echo "[1/9] 解官方 dex / Manifest"
unzip -p "$BASE" classes.dex > "$WORK/orig_classes.dex"
unzip -p "$BASE" classes7.dex > "$WORK/orig_classes7.dex"
unzip -p "$BASE" classes8.dex > "$WORK/orig_classes8.dex"
unzip -p "$BASE" AndroidManifest.xml > "$WORK/AndroidManifest.orig.xml"
"$BAKSMALI" d "$WORK/orig_classes.dex" -o "$WORK/c0" >/dev/null
"$BAKSMALI" d "$WORK/orig_classes7.dex" -o "$WORK/c7" >/dev/null
"$BAKSMALI" d "$WORK/orig_classes8.dex" -o "$WORK/c8" >/dev/null

echo "[2/9] TapTap 签名回灌 + Web 登录 + native 自退出保护静态补丁"
python3 "$SELF_DIR/patch_zwdzjs2_tapsdk.py" "$WORK/c7" "$WORK/c8"
python3 "$SELF_DIR/patch_zwdzjs2_exit.py" "$WORK/c0"
"$SMALI" a -a 34 -o "$WORK/classes.dex" "$WORK/c0" >/dev/null
"$SMALI" a -a 34 -o "$WORK/classes7.dex" "$WORK/c7" >/dev/null
"$SMALI" a -a 34 -o "$WORK/classes8.dex" "$WORK/c8" >/dev/null

echo "[3/9] 校验 TapTap 与自退出补丁"
LC_ALL=C grep -aq '490eb8f6e7d146a1763b455ebbcc0fd9' "$WORK/classes7.dex" \
  || { echo "ERROR TapSignKit patch missing" >&2; exit 1; }
"$BAKSMALI" d "$WORK/classes8.dex" \
  --classes 'Lcom/taptap/sdk/login/impl/data/model/LoginTypes$Companion;' \
  -o "$WORK/check8" >/dev/null
grep -aq 'sget-object v0, Lcom/taptap/sdk/login/impl/data/model/LoginTypes;->WEB' \
  "$WORK/check8/com/taptap/sdk/login/impl/data/model/LoginTypes\$Companion.smali" \
  || { echo "ERROR LoginTypes WEB patch missing" >&2; exit 1; }
if LC_ALL=C grep -aq 'Lcom/starry/magic/sign/SignSpoof;' "$WORK/classes7.dex" ||
   LC_ALL=C grep -aq 'Lcom/starry/magic/sign/SignSpoof;' "$WORK/classes8.dex"; then
  echo "ERROR SignSpoof found" >&2
  exit 1
fi
"$BAKSMALI" d "$WORK/classes.dex" \
  --classes 'Lcom/popcap/pvz2cthddev/AndroidGameApp;' \
  -o "$WORK/check0" >/dev/null
python3 - "$WORK/check0/com/popcap/pvz2cthddev/AndroidGameApp.smali" <<'PY'
import sys
p = sys.argv[1]
text = open(p, encoding="utf-8").read()
start = text.find(".method private Device_ExitApp()V")
if start < 0:
    raise SystemExit("ERROR Device_ExitApp missing")
end = text.find(".end method", start)
if end < 0:
    raise SystemExit("ERROR Device_ExitApp end missing")
body = text[start:end]
if "Landroid/os/Process;->killProcess(I)V" in body or "Ljava/lang/System;->exit(I)V" in body:
    raise SystemExit("ERROR Device_ExitApp still terminates the process")
if "return-void" not in body:
    raise SystemExit("ERROR Device_ExitApp guard missing")
print("[check] Device_ExitApp guard = return-void")
PY

echo "[4/9] 二进制 Manifest：Provider 首位 + MenuService + FGS 权限"
python3 "$SELF_DIR/patch_zwdzjs2_binary_manifest.py" \
  "$WORK/AndroidManifest.orig.xml" "$WORK/AndroidManifest.xml"

echo "[5/9] 组装 APK（只替换目标条目）"
cp -f "$BASE" "$WORK/p.apk"
zip -q -d "$WORK/p.apk" \
  classes.dex classes7.dex classes8.dex AndroidManifest.xml \
  META-INF/RELKEY.SF META-INF/RELKEY.RSA META-INF/MANIFEST.MF
mkdir -p "$WORK/add/lib/arm64-v8a"
cp -f "$WORK/classes.dex" "$WORK/add/classes.dex"
cp -f "$WORK/classes7.dex" "$WORK/add/classes7.dex"
cp -f "$WORK/classes8.dex" "$WORK/add/classes8.dex"
cp -f "$MENU_DEX" "$WORK/add/classes10.dex"
cp -f "$WORK/AndroidManifest.xml" "$WORK/add/AndroidManifest.xml"
cp -f "$SO" "$WORK/add/lib/arm64-v8a/libstarry_magic.so"
cp -f "$NDKCXX" "$WORK/add/lib/arm64-v8a/libc++_shared.so"
(cd "$WORK/add" && zip -X -0 -q "$WORK/p.apk" \
  classes.dex classes7.dex classes8.dex classes10.dex AndroidManifest.xml \
  lib/arm64-v8a/libstarry_magic.so lib/arm64-v8a/libc++_shared.so)

echo "[6/9] zipalign"
"$ZIPALIGN" -f -p 4 "$WORK/p.apk" "$WORK/aligned.apk"
"$ZIPALIGN" -c -p 4 "$WORK/aligned.apk"

echo "[7/9] apksigner"
mkdir -p "$(dirname "$OUT")"
rm -f "$OUT" "$OUT.idsig"
export JAVA_HOME="${JAVA_HOME:-$HOME/Library/Java/JavaVirtualMachines/jdk-17.0.2.jdk/Contents/Home}"
"$APKSIGNER" sign \
  --ks "$KS" --ks-key-alias starry \
  --ks-pass "pass:${STARRY_KS_PASS:-starry2026}" \
  --key-pass "pass:${STARRY_KS_PASS:-starry2026}" \
  --out "$OUT" "$WORK/aligned.apk"
"$APKSIGNER" verify --print-certs "$OUT" | rg 'Signer #1 certificate (DN|SHA-256)' | head -2

echo "[8/9] 包内身份/内容断言"
[[ "$("$AAPT2" dump badging "$OUT" | sed -n "s/^package: name='\([^']*\)'.*/\1/p" | head -1)" == "com.popcap.pvz2cthdbk" ]] \
  || { echo "ERROR package mismatch" >&2; exit 1; }
unzip -p "$OUT" lib/arm64-v8a/libSrc.so > "$WORK/out_libSrc.so"
unzip -p "$OUT" lib/arm64-v8a/libstarry_magic.so > "$WORK/out_libstarry_magic.so"
unzip -p "$OUT" classes10.dex > "$WORK/out_classes10.dex"
unzip -p "$OUT" classes.dex > "$WORK/out_classes.dex"
unzip -p "$OUT" classes7.dex > "$WORK/out_classes7.dex"
unzip -p "$OUT" classes8.dex > "$WORK/out_classes8.dex"
"$AAPT2" dump xmltree --file AndroidManifest.xml "$OUT" > "$WORK/out_manifest.txt"

[[ "$(sha256f "$WORK/out_libSrc.so")" == "$LIB_SRC_SHA" ]] \
  || { echo "ERROR libSrc changed (runtime hook expected)" >&2; exit 1; }
[[ "$(md5f "$WORK/out_libstarry_magic.so")" == "$(md5f "$SO")" ]] \
  || { echo "ERROR packaged libstarry_magic mismatch" >&2; exit 1; }
LC_ALL=C grep -aq 'Toggle_无限阳光' "$WORK/out_libstarry_magic.so" \
  || { echo "ERROR menu sun string missing" >&2; exit 1; }
LC_ALL=C grep -aq 'Toggle_放置无CD' "$WORK/out_libstarry_magic.so" \
  || { echo "ERROR menu cd string missing" >&2; exit 1; }
LC_ALL=C grep -aq 'starry-menu:' "$WORK/out_classes10.dex" \
  || { echo "ERROR menu dex stamp missing" >&2; exit 1; }
LC_ALL=C grep -aq 'com/starry/magic/StarryInitProvider' "$WORK/out_classes10.dex" \
  || { echo "ERROR StarryInitProvider missing" >&2; exit 1; }
grep -aq 'com.popcap.pvz2cthdbk.starryinit' "$WORK/out_manifest.txt" \
  || { echo "ERROR provider authority missing" >&2; exit 1; }
grep -aq 'com.starry.magic.menu.MenuService' "$WORK/out_manifest.txt" \
  || { echo "ERROR MenuService missing" >&2; exit 1; }

echo "[9/9] 摘要"
echo "out=$OUT"
echo "size=$(stat -f '%z' "$OUT")"
echo "md5=$(md5f "$OUT")"
echo "sha256=$(sha256f "$OUT")"
echo "libstarry_magic_md5=$(md5f "$SO")"
echo "menu_dex_md5=$(md5f "$MENU_DEX")"
