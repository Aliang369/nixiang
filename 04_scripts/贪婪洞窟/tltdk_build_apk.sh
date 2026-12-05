#!/usr/bin/env bash
# Reproducible build: native so + login dex patches + menu dex + manifest + signing.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
source "$ROOT/04_scripts/_common/env.sh"

BASE="$ROOT/02_apks/贪婪洞窟/贪婪洞窟_6.1.1_vc3799_taptap_official.apk"
DECODED="$ROOT/03_decompiled/贪婪洞窟/apktool_6.1.1_taptap_official"
STARRY="$ROOT/mod菜单/starry-mod-menu"
JNI="$STARRY/app/src/main/jni"
WORK="$ROOT/13_scratch/tltdk_pipeline"
OUT="$ROOT/08_output/贪婪洞窟"
FINAL="$OUT/贪婪洞窟_6.1.1_vc3799_tltdk_starry.apk"
UNSIGNED="$OUT/贪婪洞窟_6.1.1_vc3799_tltdk_starry-unsigned.apk"
ALIGNED="$OUT/贪婪洞窟_6.1.1_vc3799_tltdk_starry-aligned.apk"

mkdir -p "$WORK" "$OUT"

for f in "$BASE" "$DECODED/AndroidManifest.xml" "$JNI/Android_tltdk.mk"; do
  [[ -f "$f" ]] || { echo "ERROR: missing input $f" >&2; exit 1; }
done
[ "$(sha256sum "$BASE" | awk '{print $1}')" = \
  "4b1afb80711ab6a6cce517b5798bf5762132368e787c198a8752ff1d06e25e16" ] \
  || { echo "ERROR: official APK sha256 drift" >&2; exit 1; }

NDK="${TLTDK_NDK:-${ANDROID_NDK_HOME:-$LOCALAPPDATA/Android/Sdk/ndk/29.0.14033849}}"
NDK="${NDK//\\//}"
NDK_BUILD="$NDK/ndk-build.cmd"
JAVA="$NIXIANG_JAVA17/bin/java.exe"
JAVAC="$NIXIANG_JAVA17/bin/javac.exe"
SMALI_JAR="$ROOT/01_tools/smali/smali-fat.jar"
BAKSMALI_JAR="$ROOT/01_tools/smali/baksmali-fat.jar"
[[ -f "$NDK_BUILD" && -f "$JAVA" && -f "$JAVAC" && -f "$SMALI_JAR" && -f "$BAKSMALI_JAR" ]] \
  || { echo "ERROR: NDK/JDK/smali dependency missing" >&2; exit 1; }

echo "[1/8] native so"
rm -rf "$WORK/ndk" "$WORK/libs"
mkdir -p "$WORK/ndk" "$WORK/libs"
(
  cd "$JNI"
  "$NDK_BUILD" \
    NDK_PROJECT_PATH=../.. \
    APP_BUILD_SCRIPT=./Android_tltdk.mk \
    NDK_APPLICATION_MK=./Application.mk \
    APP_ABI=arm64-v8a \
    NDK_OUT="$(nixiang_win_path "$WORK/ndk")" \
    NDK_LIBS_OUT="$(nixiang_win_path "$WORK/libs")" \
    -j4
) >"$WORK/ndk.log" 2>&1 || { tail -60 "$WORK/ndk.log" >&2; exit 1; }
SO="$WORK/libs/arm64-v8a/libstarry_magic.so"
LIBCXX="$WORK/libs/arm64-v8a/libc++_shared.so"
[[ -f "$SO" && -f "$LIBCXX" ]] || { echo "ERROR: ndk-build output missing" >&2; exit 1; }
LC_ALL=C grep -aq '\[Tltdk\]' "$SO" || { echo "ERROR: so tag missing" >&2; exit 1; }
LC_ALL=C grep -aq 'tldk' "$SO" || { echo "ERROR: so game_id missing" >&2; exit 1; }
! LC_ALL=C grep -aq 'tltdk' "$SO" || { echo "ERROR: stale game_id tltdk present" >&2; exit 1; }
LC_ALL=C grep -aq 'Toggle_金砖获取百倍' "$SO" || { echo "ERROR: menu literal missing" >&2; exit 1; }

echo "[2/8] login dex"
python3 "$ROOT/04_scripts/贪婪洞窟/tltdk_build_login_dex.py" \
  --decoded "$DECODED" \
  --work "$WORK/login_work" \
  --out-dir "$WORK/login_dex" \
  --smali-jar "$SMALI_JAR" \
  --java "$JAVA"

echo "[3/8] generic Starry menu release APK"
(cd "$STARRY" && cmd //c "scripts\\win_build.cmd assembleRelease --offline") >"$WORK/gradle.log" 2>&1 \
  || { tail -60 "$WORK/gradle.log" >&2; exit 1; }
MENU_APK="$STARRY/app/build/outputs/apk/release/app-release.apk"
[[ -f "$MENU_APK" ]] || { echo "ERROR: menu APK missing" >&2; exit 1; }

echo "[4/8] menu dex + source freshness stamp"
JAVA_COMMIT="$(git -C "$ROOT" log -1 --format=%H -- "$STARRY/app/src/main/java")"
[[ -n "$JAVA_COMMIT" ]] || { echo "ERROR: Java source commit missing" >&2; exit 1; }
python3 "$ROOT/04_scripts/贪婪洞窟/tltdk_prepare_menu_dex.py" \
  --menu-apk "$MENU_APK" \
  --out "$WORK/menu/classes11.dex" \
  --work "$WORK/menu_work" \
  --stamp "starry-menu:$JAVA_COMMIT" \
  --java "$JAVA" \
  --smali-jar "$SMALI_JAR" \
  --baksmali-jar "$BAKSMALI_JAR"

echo "[5/8] binary manifest"
MAN_DEC="$WORK/manifest_dec"
mkdir -p "$MAN_DEC"
cp -f "$DECODED/AndroidManifest.xml" "$MAN_DEC/AndroidManifest.xml"
cp -f "$DECODED/apktool.yml" "$MAN_DEC/apktool.yml"
cp -Rf "$DECODED/res/." "$MAN_DEC/res/"
cp -Rf "$DECODED/original/." "$MAN_DEC/original/"
cp -Rf "$DECODED/unknown/." "$MAN_DEC/unknown/"
python3 "$ROOT/04_scripts/贪婪洞窟/tltdk_patch_manifest.py" "$MAN_DEC/AndroidManifest.xml"
"$JAVA" -jar "$ROOT/01_tools/apktool/apktool.jar" b "$(nixiang_win_path "$MAN_DEC")" \
  -o "$(nixiang_win_path "$WORK/manifest_only.apk")" >"$WORK/apktool.log" 2>&1 \
  || { tail -60 "$WORK/apktool.log" >&2; exit 1; }
unzip -p "$WORK/manifest_only.apk" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
"${AAPT2:-$NIXIANG_BUILD_TOOLS/aapt2.exe}" dump xmltree \
  --file AndroidManifest.xml "$WORK/manifest_only.apk" > "$WORK/manifest_tree.txt"
for token in \
  com.starry.magic.StarryInitProvider \
  com.starry.magic.menu.MenuService \
  org.cocos2dx.cpp.CaveApplication \
  androidx.core.app.CoreComponentFactory; do
  grep -Fq "$token" "$WORK/manifest_tree.txt" || { echo "ERROR: manifest missing $token" >&2; exit 1; }
done
python3 "$ROOT/04_scripts/_common/axml_inspect.py" "$WORK/AndroidManifest.xml" --assert-map \
  >"$WORK/axml.log" 2>&1 || { tail -40 "$WORK/axml.log" >&2; exit 1; }

echo "[6/8] surgical APK"
python3 "$ROOT/04_scripts/贪婪洞窟/tltdk_assemble_apk.py" \
  --base "$BASE" \
  --manifest "$WORK/AndroidManifest.xml" \
  --classes "$WORK/login_dex/classes.dex" \
  --classes8 "$WORK/login_dex/classes8.dex" \
  --menu-dex "$WORK/menu/classes11.dex" \
  --so "$SO" \
  --libcxx "$LIBCXX" \
  --out "$UNSIGNED"

echo "[7/8] align + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$ALIGNED"
"$NIXIANG_APKSIGNER" sign \
  --ks "$ROOT/01_tools/starry_release.jks" \
  --ks-key-alias "${STARRY_KS_ALIAS:-starry}" \
  --ks-pass "pass:${STARRY_KS_PASS:-starry2026}" \
  --key-pass "pass:${STARRY_KS_PASS:-starry2026}" \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$FINAL" "$ALIGNED"

echo "[8/8] verify"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs "$FINAL" >"$WORK/signature.txt"
"$NIXIANG_ZIPALIGN" -c -p 4 "$FINAL"
bash "$ROOT/04_scripts/_common/menu_tpl_gate.sh" --apk "$FINAL" --dex-name classes11.dex
echo "FINAL=$FINAL"
sha256sum "$FINAL"
md5sum "$FINAL"
