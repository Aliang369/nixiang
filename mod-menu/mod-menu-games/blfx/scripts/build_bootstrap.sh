#!/usr/bin/env bash
# 爆裂防线 blfx 私有薄引导 dex：blfx bootstrap + 共享 GuardBoot/GuardEd25519（编译期只读共享源码，不改共享文件）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BLFX="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$BLFX/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
SDK_ROOT="$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)"
SDK_ROOT="$(cygpath -m "$SDK_ROOT" 2>/dev/null || printf '%s' "$SDK_ROOT")"
AJAR=""
for c in "$SDK_ROOT/platforms/android-35/android.jar" "$SDK_ROOT/platforms/android-36/android.jar" "$SDK_ROOT/platforms/android-34/android.jar"; do
  if [ -f "$c" ]; then AJAR="$c"; break; fi
done
[ -n "$AJAR" ] || { echo "ERROR: android.jar missing under $SDK_ROOT" >&2; exit 1; }
JAVAC="$NIXIANG_JAVA17/bin/javac.exe"; [ -f "$JAVAC" ] || JAVAC="$NIXIANG_JAVA17/bin/javac"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
D8_JAR="$NIXIANG_BUILD_TOOLS/lib/d8.jar"
[ -f "$D8_JAR" ] || { echo "ERROR: d8.jar missing at $D8_JAR" >&2; exit 1; }
STAGE="$NIXIANG/13_scratch/blfx/bootstrap"
rm -rf "$STAGE"
mkdir -p "$STAGE/classes" "$STAGE/out"
w() { cygpath -m "$1"; }
SRCS="$STAGE/sources.txt"
{ find "$BLFX/bootstrap/src" -name "*.java"; find "$NIXIANG/mod-menu/bootstrap-shared/src" -name "*.java"; } | sort > "$SRCS"
[ -s "$SRCS" ] || { echo "ERROR: no bootstrap sources" >&2; exit 1; }
ARGV="$STAGE/javac_args.txt"
: > "$ARGV"
while IFS= read -r f; do printf '%s\n' "$(w "$f")" >> "$ARGV"; done < "$SRCS"
"$JAVAC" -nowarn -encoding UTF-8 --release 8 -classpath "$AJAR" -d "$(w "$STAGE/classes")" "@$(w "$ARGV")"
find "$STAGE/classes" -name "*.class" | sort > "$STAGE/classes.list"
[ -s "$STAGE/classes.list" ] || { echo "ERROR: no class output" >&2; exit 1; }
CLS_ARGV="$STAGE/d8_args.txt"
: > "$CLS_ARGV"
while IFS= read -r f; do printf '%s\n' "$(w "$f")" >> "$CLS_ARGV"; done < "$STAGE/classes.list"
"$JAVA_BIN" -cp "$(w "$D8_JAR")" com.android.tools.r8.D8 --min-api 21 --lib "$AJAR" --output "$(w "$STAGE/out")" "@$(w "$CLS_ARGV")"
[ -f "$STAGE/out/classes.dex" ] || { echo "ERROR: d8 produced no classes.dex" >&2; exit 1; }
mkdir -p "$BLFX/build/bootstrap"
cp -f "$STAGE/out/classes.dex" "$BLFX/build/bootstrap/bootstrap.dex"
SO="$BLFX/build/bootstrap/bootstrap.dex"
for t in BlfxInitProvider BlfxPayloadLoader BlfxHooks BlfxResourceContext GuardBoot GuardEd25519; do
  LC_ALL=C grep -aqF "$t" "$SO" || { echo "ERROR: bootstrap dex missing $t" >&2; exit 1; }
done
for bad in StarryInitProvider SignSpoof libstarry_magic; do
  if LC_ALL=C grep -aqF "$bad" "$SO"; then echo "ERROR: bootstrap dex contains forbidden $bad" >&2; exit 1; fi
done
echo "[bootstrap] done -> $SO ($(wc -c < "$SO" | tr -d ' ') B)"
