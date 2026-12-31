#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
WLDA="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$WLDA/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export PYTHONUTF8=1
PY_BIN="${NIXIANG_PYTHON:-python}"
SDK_ROOT="$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)"
AJAR=""
for c in "$SDK_ROOT/platforms/android-35/android.jar" "$SDK_ROOT/platforms/android-36/android.jar"; do
  if [ -f "$c" ]; then AJAR="$c"; break; fi
done
[ -n "$AJAR" ] || { echo "ERROR: android.jar missing" >&2; exit 1; }
JAVAC="$NIXIANG_JAVA17/bin/javac.exe"; [ -f "$JAVAC" ] || JAVAC="$NIXIANG_JAVA17/bin/javac"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
D8_JAR="$NIXIANG_BUILD_TOOLS/lib/d8.jar"
[ -f "$D8_JAR" ] || { echo "ERROR: d8.jar missing" >&2; exit 1; }
STAGE="$NIXIANG/13_scratch/wlda_bootstrap"
rm -rf "$STAGE"
mkdir -p "$STAGE/classes" "$STAGE/out_inject" "$STAGE/out_fw"
w() { cygpath -m "$1"; }
# 注入官方 classes2.dex 的只有 WldaCargo 一个类；其余框架类打包成独立 framework.dex 放进 XGYX。
SRCS="$STAGE/sources.txt"
ALL_SRCS="$STAGE/all_sources.txt"
find "$WLDA/bootstrap/src" -name "*.java" | sort > "$ALL_SRCS"
[ -s "$ALL_SRCS" ] || { echo "ERROR: no bootstrap sources" >&2; exit 1; }
printf '%s\n' "$(w "$WLDA/bootstrap/src/com/starry/magic/wlda/WldaCargo.java")" > "$SRCS"
ARGV="$STAGE/javac_args.txt"
: > "$ARGV"
while IFS= read -r f; do printf '%s\n' "$(w "$f")" >> "$ARGV"; done < "$ALL_SRCS"
"$JAVAC" -nowarn -encoding UTF-8 --release 8 -classpath "$(w "$AJAR")" -d "$(w "$STAGE/classes")" "@$(w "$ARGV")"

CLS_INJ="$STAGE/inject.list"
find "$STAGE/classes" -name "WldaCargo*.class" | sort > "$CLS_INJ"
[ -s "$CLS_INJ" ] || { echo "ERROR: WldaCargo class not compiled" >&2; exit 1; }
CLS_ARGV="$STAGE/d8_inject.txt"
: > "$CLS_ARGV"
while IFS= read -r f; do printf '%s\n' "$(w "$f")" >> "$CLS_ARGV"; done < "$CLS_INJ"
"$JAVA_BIN" -cp "$(w "$D8_JAR")" com.android.tools.r8.D8 --min-api 24 --lib "$(w "$AJAR")" --output "$(w "$STAGE/out_inject")" "@$(w "$CLS_ARGV")"
[ -f "$STAGE/out_inject/classes.dex" ] || { echo "ERROR: inject d8 failed" >&2; exit 1; }

CLS_FW="$STAGE/fw.list"
find "$STAGE/classes" -name "*.class" | grep -v "WldaCargo" | sort > "$CLS_FW"
[ -s "$CLS_FW" ] || { echo "ERROR: framework classes missing" >&2; exit 1; }
CLS_ARGV2="$STAGE/d8_fw.txt"
: > "$CLS_ARGV2"
while IFS= read -r f; do printf '%s\n' "$(w "$f")" >> "$CLS_ARGV2"; done < "$CLS_FW"
"$JAVA_BIN" -cp "$(w "$D8_JAR")" com.android.tools.r8.D8 --min-api 24 --lib "$(w "$AJAR")" --output "$(w "$STAGE/out_fw")" "@$(w "$CLS_ARGV2")"
[ -f "$STAGE/out_fw/classes.dex" ] || { echo "ERROR: framework d8 failed" >&2; exit 1; }

mkdir -p "$WLDA/build/bootstrap"
cp -f "$STAGE/out_inject/classes.dex" "$WLDA/build/bootstrap/bootstrap.dex"
cp -f "$STAGE/out_fw/classes.dex" "$WLDA/build/bootstrap/framework.dex"
echo "[bootstrap] inject=$WLDA/build/bootstrap/bootstrap.dex ($(wc -c < "$WLDA/build/bootstrap/bootstrap.dex") B)"
echo "[bootstrap] framework=$WLDA/build/bootstrap/framework.dex ($(wc -c < "$WLDA/build/bootstrap/framework.dex") B)"
