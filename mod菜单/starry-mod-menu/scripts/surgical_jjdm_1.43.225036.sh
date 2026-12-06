#!/usr/bin/env bash
# 境界刀鸣 1.43.225036 一键出包：框架 dex + 双 ABI so + killer dex + 外科 zip + 签名。
#
# 用法：
#   bash scripts/surgical_jjdm_1.43.225036.sh
#   JJDM_SKIP_GRADLE=1 JJDM_STARRY_APK=... \
#   JJDM_SKIP_NDK=1 JJDM_SO_X86=... JJDM_SO_ARM=... \
#   JJDM_SKIP_KILLER=1 JJDM_KILLER_DEX=... \
#     bash scripts/surgical_jjdm_1.43.225036.sh
#
# 产物：08_output/境界刀鸣/境界刀鸣_1.43.225036_三功能_jjdm-releaseSigned.apk
set -euo pipefail

ROOT_POSIX="${NIXIANG_ROOT:-$(cd "$(dirname "$0")/../../.." && pwd)}"
ROOT="$(cd "$ROOT_POSIX" && pwd -W 2>/dev/null || pwd)"
VER="1.43.225036"
PKG="com.blade.bd"
PROJECT="$ROOT/mod菜单/starry-mod-menu"
BASE="$ROOT/02_apks/境界刀鸣/境界刀鸣_${VER}_taptap_official_from_device.apk"
OUT="$ROOT/08_output/境界刀鸣/境界刀鸣_${VER}_三功能_jjdm-releaseSigned.apk"
WORK="$ROOT/13_scratch/jjdm_143_build"

ANDROID_HOME="${ANDROID_HOME:-C:/Users/Administrator/AppData/Local/Android/Sdk}"
BUILD_TOOLS="${ANDROID_BUILD_TOOLS:-$ANDROID_HOME/build-tools/35.0.0}"
JAVA_HOME="${JAVA_HOME:-C:/Program Files/Microsoft/jdk-17.0.20.101-hotspot}"
NDK="${ANDROID_NDK_HOME:-$ANDROID_HOME/ndk/27.0.12077973}"
export ANDROID_HOME JAVA_HOME
export PATH="$JAVA_HOME/bin:$PATH"

[[ -f "$BASE" ]] || { echo "ERROR: missing base $BASE"; exit 1; }
mkdir -p "$WORK"

LP_MOVED=0
restore_lp() {
  if [[ "$LP_MOVED" == "1" && -f "$PROJECT/local.properties.mac.tmp" ]]; then
    mv -f "$PROJECT/local.properties.mac.tmp" "$PROJECT/local.properties"
    LP_MOVED=0
  fi
}
trap restore_lp EXIT

if [[ "${JJDM_SKIP_GRADLE:-0}" == "1" ]]; then
  STARRY_APK="${JJDM_STARRY_APK:?JJDM_STARRY_APK required when JJDM_SKIP_GRADLE=1}"
else
  echo "[1/4] gradle assembleRelease（输出到 ASCII 目录）"
  cat > "$WORK/gradle_ascii.init.gradle" <<EOF
allprojects {
    buildDir = new File("$ROOT/13_scratch/jjdm_143_build/gradle_out/" + (project.path == ':' ? 'root' : project.path.substring(1).replace(':', '_')))
}
EOF
  [[ -f "$PROJECT/local.properties" ]] && { mv -f "$PROJECT/local.properties" "$PROJECT/local.properties.mac.tmp"; LP_MOVED=1; }
  ( cd "$PROJECT" && ./gradlew :app:assembleRelease --console=plain \
      --init-script "$WORK/gradle_ascii.init.gradle" \
      --project-cache-dir "$WORK/gradle_cache" )
  restore_lp
  STARRY_APK="$WORK/gradle_out/app/outputs/apk/release/app-release.apk"
fi
[[ -f "$STARRY_APK" ]] || { echo "ERROR: missing starry apk $STARRY_APK"; exit 1; }

if [[ "${JJDM_SKIP_NDK:-0}" == "1" ]]; then
  SO_X86="${JJDM_SO_X86:?JJDM_SO_X86 required when JJDM_SKIP_NDK=1}"
  SO_ARM="${JJDM_SO_ARM:?JJDM_SO_ARM required when JJDM_SKIP_NDK=1}"
else
  echo "[2/4] ndk-build（arm64-v8a + x86_64）"
  [[ -x "$NDK/ndk-build.cmd" || -x "$NDK/ndk-build" ]] || { echo "ERROR: missing NDK $NDK"; exit 1; }
  NDK_BIN="$NDK/ndk-build.cmd"
  [[ -x "$NDK_BIN" ]] || NDK_BIN="$NDK/ndk-build"
  rm -rf "$WORK/ndk_obj" "$WORK/ndk_libs"
  ( cd "$PROJECT/app/src/main/jni" && \
    "$NDK_BIN" NDK_PROJECT_PATH=../.. APP_BUILD_SCRIPT=./Android_jjdm.mk \
      NDK_APPLICATION_MK=./Application.mk APP_ABI="arm64-v8a x86_64" \
      NDK_OUT="$WORK/ndk_obj" NDK_LIBS_OUT="$WORK/ndk_libs" -j"${JJDM_JOBS:-8}" )
  SO_X86="$WORK/ndk_libs/x86_64/libstarry_magic.so"
  SO_ARM="$WORK/ndk_libs/arm64-v8a/libstarry_magic.so"
fi
[[ -f "$SO_X86" && -f "$SO_ARM" ]] || { echo "ERROR: missing so $SO_X86 / $SO_ARM"; exit 1; }

if [[ "${JJDM_SKIP_KILLER:-0}" == "1" ]]; then
  KILLER_DEX="${JJDM_KILLER_DEX:?JJDM_KILLER_DEX required when JJDM_SKIP_KILLER=1}"
else
  echo "[3/4] killer dex（官方证书烘焙）"
  bash "$PROJECT/scripts/build_jjdm_killer_dex.sh" "$BASE" "$WORK/killer_dex"
  KILLER_DEX="$WORK/killer_dex/classes.dex"
fi
[[ -f "$KILLER_DEX" ]] || { echo "ERROR: missing killer dex $KILLER_DEX"; exit 1; }

echo "[4/4] surgical zip + sign"
python "$PROJECT/scripts/assemble_jjdm_1.43.225036.py" \
  --base "$BASE" \
  --starry-apk "$STARRY_APK" \
  --so-x86 "$SO_X86" \
  --so-arm "$SO_ARM" \
  --killer-dex "$KILLER_DEX" \
  --work "$WORK/assemble" \
  --out "$OUT" \
  --build-tools "$BUILD_TOOLS" \
  --java "$JAVA_HOME/bin/java.exe" \
  --ks "$ROOT/01_tools/starry_release.jks"

"$BUILD_TOOLS/apksigner.bat" verify --print-certs "$OUT" | head -6
echo "[done] $OUT"
