#!/usr/bin/env bash
# 弓箭传说2（gjc2）Windows/MSYS 公共平台适配层
# 蓝本：04_scripts/弓箭传说2/gjc2_build_so.sh、gjc2_sign.sh、surgical_gjc2_1.1.9.sh
# 本文件只做平台适配（路径/工具解析/linux stat 替代），不承载玩法或门禁判据。
set -u

_GJC2_COMMON_HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
NIXIANG="$(cd "${_GJC2_COMMON_HERE}/../.." && pwd)"
GAME="弓箭传说2"
VERSION="${GJC2_VERSION:-1.2.0}"
PKG="com.xq.archeroii.ua"
TAG="gjc2"
HOST="${NIXIANG_HOST:-}"
export NIXIANG GAME VERSION PKG TAG

# shellcheck source=../_common/env.sh
. "$NIXIANG/04_scripts/_common/env.sh"

STARRY_SRC="$NIXIANG/mod菜单/starry-mod-menu"
JNI_DIR="$STARRY_SRC/app/src/main/jni"
OUT_LIBS="$STARRY_SRC/libs_gjc2"
SURGICAL_DIR="$NIXIANG/07_patched/$GAME/surgical"
OUT_DIR="$NIXIANG/08_output/$GAME"
BASE_APK="${GJC2_BASE_APK:-$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_taptap_official_from_device.apk}"
BASE_MD5="db465d67f6aa8c810d41ee715b1a7d93"
BUILD_ROOT="$NIXIANG/13_scratch/gjc2_build"
PY="${NIXIANG_PYTHON:-}"

md5f() {
  if command -v md5 >/dev/null 2>&1; then md5 -q "$1"; else md5sum "$1" | awk '{print $1}'; fi
}
sha256f() {
  if command -v shasum >/dev/null 2>&1; then shasum -a 256 "$1" | awk '{print $1}'; else sha256sum "$1" | awk '{print $1}'; fi
}
filesize() {
  if stat -f %z "$1" >/dev/null 2>&1; then stat -f %z "$1"; else stat -c %s "$1"; fi
}
ncpu() {
  if command -v nproc >/dev/null 2>&1; then nproc
  elif command -v sysctl >/dev/null 2>&1; then sysctl -n hw.ncpu 2>/dev/null || echo 4
  else echo 4; fi
}
winpath() {
  if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s\n' "$1"; fi
}
resolve_ndk() {
  local cand root v
  for cand in "${ANDROID_NDK_HOME:-}" "${ANDROID_NDK_ROOT:-}"; do
    [ -n "$cand" ] && [ -d "$cand" ] && { printf '%s\n' "$cand"; return 0; }
  done
  if [ -n "${LOCALAPPDATA:-}" ]; then
    root="$(winpath "$LOCALAPPDATA")/Android/Sdk/ndk"
    for v in 27.0.12077973 29.0.14033849; do
      [ -d "$root/$v" ] && { printf '%s\n' "$root/$v"; return 0; }
    done
  fi
  return 1
}

NDK_DIR="$(resolve_ndk || true)"
BUILD_TOOLS="${NIXIANG_BUILD_TOOLS:-}"
JAVA_HOME_J17="${NIXIANG_JAVA17:-}"
JAVA_BIN="$JAVA_HOME_J17/bin/java.exe"
[ -f "$JAVA_BIN" ] || JAVA_BIN="$JAVA_HOME_J17/bin/java"
JAVAC_BIN="$JAVA_HOME_J17/bin/javac.exe"
[ -f "$JAVAC_BIN" ] || JAVAC_BIN="$JAVA_HOME_J17/bin/javac"
JAR_BIN="$JAVA_HOME_J17/bin/jar.exe"
[ -f "$JAR_BIN" ] || JAR_BIN="$JAVA_HOME_J17/bin/jar"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
SMALI_FAT="$NIXIANG/01_tools/smali/smali-fat.jar"
BAKSMALI_FAT="$NIXIANG/01_tools/smali/baksmali-fat.jar"
ZIPALIGN_BIN="${NIXIANG_ZIPALIGN:-}"
APKSIGNER_BIN="${NIXIANG_APKSIGNER:-}"
KS="$NIXIANG/01_tools/starry_release.jks"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
KS_PASS="${STARRY_KS_PASS:-starry2026}"

if [ -n "$BUILD_TOOLS" ]; then
  export ANDROID_SDK_ROOT="$(cd "$BUILD_TOOLS/../.." && pwd)"
  export ANDROID_HOME="$ANDROID_SDK_ROOT"
fi
