#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PPKDC2="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$PPKDC2/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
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
STAGE="$NIXIANG/13_scratch/ppkdc2_bootstrap"
rm -rf "$STAGE"
mkdir -p "$STAGE/classes" "$STAGE/out"
w() { cygpath -m "$1"; }
SRCS="$STAGE/sources.txt"
{ find "$PPKDC2/bootstrap/src" -name "*.java"; find "$NIXIANG/mod-menu/bootstrap-shared/src" -name "GuardEd25519.java"; } | sort > "$SRCS"
[ -s "$SRCS" ] || { echo "ERROR: no bootstrap sources" >&2; exit 1; }
ARGV="$STAGE/javac_args.txt"
: > "$ARGV"
while IFS= read -r f; do printf '%s\n' "$(w "$f")" >> "$ARGV"; done < "$SRCS"
"$JAVAC" -nowarn -encoding UTF-8 --release 8 -classpath "$(w "$AJAR")" -d "$(w "$STAGE/classes")" "@$(w "$ARGV")"
CLS_LIST="$STAGE/classes.list"
find "$STAGE/classes" -name "*.class" | sort > "$CLS_LIST"
[ -s "$CLS_LIST" ] || { echo "ERROR: no class output" >&2; exit 1; }
CLS_ARGV="$STAGE/d8_args.txt"
: > "$CLS_ARGV"
while IFS= read -r f; do printf '%s\n' "$(w "$f")" >> "$CLS_ARGV"; done < "$CLS_LIST"
"$JAVA_BIN" -cp "$(w "$D8_JAR")" com.android.tools.r8.D8 --min-api 21 --lib "$(w "$AJAR")" --output "$(w "$STAGE/out")" "@$(w "$CLS_ARGV")"
[ -f "$STAGE/out/classes.dex" ] || { echo "ERROR: d8 produced no classes.dex" >&2; exit 1; }
mkdir -p "$PPKDC2/build/bootstrap"
cp -f "$STAGE/out/classes.dex" "$PPKDC2/build/bootstrap/classes6.dex"
echo "[bootstrap] dex → $PPKDC2/build/bootstrap/classes6.dex ($(wc -c < "$PPKDC2/build/bootstrap/classes6.dex") B)"
SMALI_DIR="$PPKDC2/build/bootstrap/smali"
BAKSMALI_JAR="$NIXIANG/01_tools/smali/baksmali-fat.jar"
rm -rf "$SMALI_DIR"
"$JAVA_BIN" -jar "$(w "$BAKSMALI_JAR")" d --debug-info false -a 29 -o "$(w "$SMALI_DIR")" "$(w "$PPKDC2/build/bootstrap/classes6.dex")"
[ -d "$SMALI_DIR/com/starry/magic/ppkdc2" ] || { echo "ERROR: bootstrap smali missing" >&2; exit 1; }
echo "[bootstrap] smali → $SMALI_DIR ($(find "$SMALI_DIR" -name '*.smali' | wc -l | tr -d ' ') files)"